#include "game_runtime.h"
#include "race_art_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t native_return = 0xfffffff0u;
enum { MAX_CALLBACKS = 500000, MAX_RACE_PHASE = 1500000 };

static _Noreturn void fail(XtrGame *g, XtrGameErrorKind kind, const char *reason, uint32_t address)
{
    g->error.kind = kind;
    g->error.address = address;
    snprintf(g->error.detail, sizeof g->error.detail, "%s", reason);
    if (g->step_depth) {
        const XtrCallbackState *f = &g->frame;
        if (kind == XTR_GAME_READ_FAULT || kind == XTR_GAME_WRITE_FAULT)
            fprintf(stderr, "Guest PC $%08x (native entry $%08x)\n", f->pc, g->last_entry);
        else if (kind == XTR_GAME_FAULT)
            fprintf(stderr, "Guest PC $%08x, native entry $%08x, return $%08x, A0 $%08x, D0 $%08x\n",
                    f->pc, g->last_entry, xtr_storage_peek32(&g->storage, f->a[7]), f->a[0], f->d[0]);
    }
    longjmp(g->unwind, 1);
    abort();  /* clib2's declaration does not annotate longjmp as noreturn. */
}

static void fatal(void *ctx, const char *reason, uint32_t address)
{
    fail(ctx, XTR_GAME_FAULT, reason, address);
}

static _Noreturn void no_memory(XtrGame *g) { fail(g, XTR_GAME_NO_MEMORY, "Out of memory", 0); }

static _Noreturn void path_error(XtrGame *g, const char *reason, const char *root, const char *name)
{
    char text[sizeof g->error.detail];
    snprintf(text, sizeof text, "%s%s%s%s", reason, root, root[0] ? "/" : "", name);
    fail(g, XTR_GAME_HOST_ERROR, text, 0);
}

static void service_fault(void *ctx, const XtrFrontServiceFault *fault)
{
    XtrGame *g = ctx;
    if (fault->reason) fatal(g, fault->reason, fault->address);
    switch (fault->file) {
    case XTR_FILE_OK: return;
    case XTR_FILE_NO_MEMORY: no_memory(g);
    case XTR_FILE_INVALID_PATH: fatal(g, "invalid relative FrontEnd asset path", fault->address); return;
    case XTR_FILE_COMPRESSED:
        path_error(g, "Compressed FrontEnd asset not staged: ", "", fault->name);
    case XTR_FILE_PACKED_BACKDROP_MISSING:
        fail(g, XTR_GAME_HOST_ERROR, "Packed FrontEnd Backdrop is missing from the asset stage", 0);
    case XTR_FILE_ABSENT: case XTR_FILE_BAD_SIZE:
        path_error(g, "Missing or invalid FrontEnd asset ", "", fault->name);
    case XTR_FILE_IO: case XTR_FILE_CALLBACK_FAILED:
        path_error(g, "Could not read FrontEnd asset ", "", fault->name);
    }
}

static void program_fault(void *ctx, XtrRaceProgramFault fault)
{
    if (fault.out_of_memory) no_memory(ctx);
    if (fault.reason) fatal(ctx, fault.reason, fault.address);
}

static void art_fault(void *ctx, const XtrArtFault *fault)
{
    XtrGame *g = ctx;
    if (fault->reason) fail(g, XTR_GAME_HOST_ERROR, fault->reason, 0);
    if (fault->status == XTR_FILE_NO_MEMORY) no_memory(g);
    if (fault->status != XTR_FILE_OK) path_error(g, "Missing or invalid FrontEnd file: ", g->art_path, fault->name);
}

static void require_image(XtrGame *g, XtrImageFault fault, const char *path)
{
    if (fault.reason) fail(g, XTR_GAME_HOST_ERROR, fault.reason, 0);
    if (fault.file == XTR_FILE_NO_MEMORY) no_memory(g);
    if (fault.file != XTR_FILE_OK) path_error(g, "Missing or invalid FrontEnd file: ", "", path);
}

static uint8_t *access(XtrGame *g, uint32_t at, uint32_t size, bool read)
{
    uint8_t *p = xtr_storage_write_span(&g->storage, at, size);
    if (!p) fail(g, read ? XTR_GAME_READ_FAULT : XTR_GAME_WRITE_FAULT, "Invalid callback memory access", at);
    return p;
}

/* The callback stack still admits original packed longwords. Preserve
 * the aligned checks and split only the byte/word/byte packed form. */
static uint16_t read16(void *ctx, uint32_t at)
{
    if (at & 1u) fail(ctx, XTR_GAME_READ_FAULT, "Unaligned callback word", at);
    const uint8_t *p = access(ctx, at, 2, true);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t read32(void *ctx, uint32_t at)
{
    XtrGame *g = ctx;
    if (at & 1u) fail(g, XTR_GAME_READ_FAULT, "Unaligned callback longword", at);
    const uint8_t *p = xtr_storage_read_span(&g->storage, at, 4);
    if (p) return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    const uint32_t high = read16(g, at);
    return (high << 16) | read16(g, at + 2);
}

static void write16(void *ctx, uint32_t at, uint16_t v)
{
    if (at & 1u) fail(ctx, XTR_GAME_WRITE_FAULT, "Unaligned callback word", at);
    uint8_t *p = access(ctx, at, 2, false);
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void write32(void *ctx, uint32_t at, uint32_t v)
{
    XtrGame *g = ctx;
    if (at & 1u) fail(g, XTR_GAME_WRITE_FAULT, "Unaligned callback longword", at);
    uint8_t *p = xtr_storage_write_span(&g->storage, at, 4);
    if (p) {
        p[0] = (uint8_t)(v >> 24);
        p[1] = (uint8_t)(v >> 16);
        p[2] = (uint8_t)(v >> 8);
        p[3] = (uint8_t)v;
    } else {
        write16(g, at, (uint16_t)(v >> 16));
        write16(g, at + 2, (uint16_t)v);
    }
}

static bool load(void *ctx, uint32_t at, const uint8_t *p, size_t size)
{
    XtrGame *g = ctx;
    return xtr_storage_load(&g->storage, at, p, size);
}

static void push_packed(void *ctx, uint32_t continuation)
{
    XtrGame *g = ctx;
    const uint32_t at = (g->frame.a[7] -= 4);
    if (!(at & 1u)) write32(g, at, continuation);
    else {
        *access(g, at, 1, false) = (uint8_t)(continuation >> 24);
        write16(g, at + 1, (uint16_t)(continuation >> 8));
        *access(g, at + 3, 1, false) = (uint8_t)continuation;
    }
}

static uint32_t pop(void *ctx, bool packed)
{
    XtrGame *g = ctx;
    const uint32_t at = g->frame.a[7];
    uint32_t value;
    if (!packed || !(at & 1u)) value = read32(g, at);
    else {
        const uint32_t high = *access(g, at, 1, true);
        const uint32_t middle = read16(g, at + 1);
        value = (high << 24) | (middle << 8) | *access(g, at + 3, 1, true);
    }
    g->frame.a[7] += 4;
    return value;
}

static uint8_t *menu_span(void *ctx, uint32_t at, uint32_t bytes)
{
    XtrGame *g = ctx;
    uint8_t *p = xtr_storage_write_span(&g->storage, at, bytes);
    if (!p) fatal(g, "track loader buffer is outside its storage range", at);
    return p;
}

static uint8_t *service_span(void *ctx, uint32_t at, uint32_t bytes)
{
    XtrGame *g = ctx;
    uint8_t *p = xtr_storage_write_span(&g->storage, at, bytes);
    if (!p) fatal(g, "unmapped FrontEnd allocation", at);
    return p;
}

static uint8_t *render_span(void *ctx, uint32_t at, uint32_t bytes)
{
    XtrGame *g = ctx;
    uint8_t *p = xtr_storage_write_span(&g->storage, at, bytes);
    if (!p) fatal(g, "XTR render data is outside its storage range", g->frame.pc);
    return p;
}

static XtrEffectMemory effects(void *ctx)
{
    return (XtrEffectMemory){ctx, menu_span, 0x8e2d7c, read32(ctx, 0x8e154a), 0x8e38bc};
}

static XtrEffectMemory render_memory(void *ctx)
{
    XtrEffectMemory m = effects(ctx);
    m.memory = render_span;
    return m;
}

static void step(void *ctx)
{
    XtrGame *g = ctx;
    g->last_entry = g->frame.pc;
    ++g->step_depth;
    if (!xtr_race_live_step(&g->race) && !xtr_frontend_live_step(&g->front))
        fatal(g, "no native XTR handler at original entry", g->frame.pc);
    --g->step_depth;
}

static void until(XtrGame *g, uint32_t target, unsigned limit)
{
    while (g->frame.pc != target) {
        if (!limit--) fatal(g, "FrontEnd did not reach the next tick boundary", g->frame.pc);
        step(g);
    }
}

static void call(void *ctx, uint32_t entry)
{
    XtrGame *g = ctx;
    const uint32_t caller = g->frame.pc;
    g->frame.a[7] -= 4;
    write32(g, g->frame.a[7], native_return);
    g->frame.pc = entry;
    until(g, native_return, MAX_CALLBACKS);
    g->frame.pc = caller;
}

static void phase(void *ctx, uint32_t entry, uint32_t continuation)
{
    XtrGame *g = ctx;
    push_packed(g, continuation);
    g->frame.pc = entry;
    until(g, continuation, MAX_RACE_PHASE);
}

static void record_export(void *ctx, unsigned deferred)
{
    XtrGame *g = ctx;
    if (g->trace & XTR_GAME_TRACE_STANDINGS) {
        ++g->race_exports;
        g->deferred_drivers += deferred;
    }
}

static void require_present(XtrGame *g, XtrRacePresentResult status)
{
    if (status.error) fatal(g, status.error, status.address);
}

static void publish(void *ctx)
{
    XtrGame *g = ctx;
    if (!g->renderer.canvas.pixels)
        require_present(g, xtr_race_present_capture(&g->storage, g->indices, &g->indexed_bytes));
    ++g->race_frames;
}

static void race_stage(void *ctx, XtrRaceFieldStage stage)
{
    XtrGame *g = ctx;
    xtr_race_live_stage(&g->race, stage);
}

static void race_input(void *ctx, uint8_t controls, bool fire)
{
    XtrGame *g = ctx;
    xtr_race_live_input(&g->race, controls, fire, g->input.key);
}

static bool returned_to_menu(void *ctx)
{
    const XtrGame *g = ctx;
    return !g->racing && xtr_frontend_field_boundary(g->frame.pc, false, 0);
}

static void advance_race(void *ctx, uint8_t controls)
{
    XtrGame *g = ctx;
    xtr_race_live_advance(&g->race, controls);
}

static void redraw(void *ctx)
{
    XtrGame *g = ctx;
    xtr_frontend_live_redraw(&g->front);
}

static void shutdown_live(void *ctx)
{
    XtrGame *g = ctx;
    if (xtr_frontend_live_shutdown(&g->front)) xtr_music_stop(&g->music);
}

static void load_race_sound(void *ctx)
{
    XtrGame *g = ctx;
    xtr_frontend_live_load_race_sound(&g->front);
}

static void bind(XtrGame *g)
{
    const XtrMenuMemory m = {g, menu_span};
    const uint8_t *stock = g->have_stock_controls ? g->stock_controls : NULL;
    const bool standings = (g->trace & XTR_GAME_TRACE_STANDINGS) != 0;
    g->front = (XtrFrontendLive){
        .draw = {m, &g->frame, g->art, &g->editor, call},
        .services = &g->services, .storage = &g->storage, .input = &g->input,
        .awaiting_confirm_release = &g->awaiting_confirm_release,
        .trace = standings ? &g->competition_trace : NULL,
        .push_packed = push_packed, .pop = pop, .fatal = fatal, .service_fault = service_fault, .art_fault = art_fault,
    };
    xtr_frontend_live_bind(&g->front);
    g->race = (XtrRaceLive){
        .gameplay = {
            .context = g, .frame = &g->frame, .effects = effects, .render_memory = render_memory, .call = call,
            .record_export = record_export, .ports = g->input.port, .awaiting_release = &g->awaiting_release,
            .palette = g->palette, .renderer = &g->renderer,
            .contacts = g->trace & XTR_GAME_TRACE_CONTACTS ? &g->contact_trace : NULL,
            .drivers = g->trace & XTR_GAME_TRACE_AI ? &g->driver_trace : NULL,
            .progress = standings ? &g->progress_trace : NULL, .trace_renderer = (g->trace & XTR_GAME_TRACE_RENDER) != 0,
        },
        .program = {m, &g->frame, &g->image, &g->services.heap, &g->storage, &g->audio,
                    &g->racing, &g->awaiting_release, load_race_sound, step, publish},
        .loop = {g, &g->frame, read16, read32, write16, write32, push_packed, pop, phase,
                 race_stage, race_input, returned_to_menu, step},
        .services = &g->services, .music = &g->music, .input = &g->input, .stock_controls = stock,
        .program_fault = program_fault, .service_fault = service_fault,
    };
    xtr_race_live_bind(&g->race);
    g->field = (XtrFrontendField){
        m, &g->frame, &g->input, &g->editor, &g->awaiting_confirm_release, &g->racing,
        XTR_RACE_FRAME_PUBLISHED, advance_race, redraw, step, shutdown_live, stock,
    };
}

static char *copy_path(XtrGame *g, const char *path)
{
    const size_t n = strlen(path) + 1;
    char *copy = malloc(n);
    if (!copy) no_memory(g);
    memcpy(copy, path, n);
    return copy;
}

XtrGame *xtr_game_open(const XtrGamePaths *paths, uint32_t seed, unsigned trace, XtrGameError *error)
{
    XtrGame *g = calloc(1, sizeof *g);
    if (!g) {
        *error = (XtrGameError){.kind = XTR_GAME_NO_MEMORY, .detail = "Out of memory"};
        return NULL;
    }
    if (setjmp(g->unwind)) {
        *error = g->error;
        xtr_game_close(g);
        return NULL;
    }
    g->art_path = copy_path(g, paths->art);
    g->assets = copy_path(g, paths->assets);
    g->packed = copy_path(g, paths->packed);
    g->save = copy_path(g, paths->save);
    g->trace = trace;
    g->awaiting_release = true;
    if (!xtr_storage_create(&g->storage)) no_memory(g);
    const XtrArtFault art = xtr_frontend_art_open(&g->art, g->art_path);
    art_fault(g, &art);
    require_image(g, xtr_front_image_install(&g->storage, paths->program), paths->program);
    const XtrFrontServiceMemory mem = {{g, service_span}, read32, load};
    const XtrAssetRoots roots = {g->assets, g->packed, g->save};
    if (!xtr_front_services_open(&g->services, mem, roots, NULL, 0, seed)) no_memory(g);
    const XtrAssetRoots builtin = {.assets = g->assets};
    g->have_stock_controls = xtr_asset_read_setting(&builtin, ".controls",
        g->stock_controls, sizeof g->stock_controls) == XTR_FILE_OK;
    bind(g);
    xtr_frontend_live_boot(&g->front);
    require_image(g, xtr_race_image_open(&g->image, &g->services.heap, paths->race), paths->race);
    *error = (XtrGameError){0};
    return g;
}

void xtr_game_close(XtrGame *g)
{
    if (!g) return;
    xtr_race_renderer_release(&g->renderer);
    xtr_race_image_close(&g->image);
    xtr_frontend_live_close(&g->front);
    xtr_race_audio_destroy(&g->audio);
    xtr_front_services_close(&g->services);
    xtr_frontend_art_close(g->art);
    xtr_storage_destroy(&g->storage);
    free(g->save);
    free(g->art_path);
    free(g->packed);
    free(g->assets);
    free(g);
}

/* Each public boundary covers only C frames. A failed game operation
 * leaves one terminal diagnostic and returns normally to SDL or replay. */
bool xtr_game_tick(XtrGame *g, const XtrInputFrame *input)
{
    if (g->error.kind) return false;
    if (setjmp(g->unwind)) return false;
    const XtrMenuScene scene = xtr_frontend_art_scene(g->art);
    if (!xtr_frontend_tick(&g->field, input, scene == XTR_SCENE_PICKER || scene == XTR_SCENE_PREVIEW))
        fatal(g, "FrontEnd did not reach the next tick boundary", g->frame.pc);
    if (g->racing && !g->race_art_loaded) {
        const XtrArtFault art = xtr_race_art_load(g->art_path, &g->race_art);
        art_fault(g, &art);
        g->race_art_loaded = true;
    }
    if (g->renderer.smooth) {
        if (g->racing && !xtr_game_paused(g)) xtr_render_sample_motion(&g->renderer, render_memory(g));
        else g->renderer.have_motion = false;
    }
    return true;
}

unsigned xtr_game_frame_width(const XtrGame *g)
{
    return g->racing && g->renderer.canvas.pixels ? g->renderer.canvas.output_width : XTR_CHUNKY_WIDTH;
}

unsigned xtr_game_frame_height(const XtrGame *g)
{
    return g->racing && g->renderer.canvas.output_height ? g->renderer.canvas.output_height : XTR_CHUNKY_HEIGHT;
}

bool xtr_game_compose_frame(XtrGame *g, uint32_t *screen, size_t capacity)
{
    return xtr_game_compose_pitched(g, screen, xtr_game_frame_width(g), capacity);
}

bool xtr_game_compose_pitched(XtrGame *g, uint32_t *screen, unsigned pitch, size_t capacity)
{
    return xtr_game_compose_format(g, screen, pitch, capacity, XTR_PIXEL_ARGB);
}

bool xtr_game_compose_format(XtrGame *g, uint32_t *screen, unsigned pitch, size_t capacity, XtrPixelFormat format)
{
    const unsigned width = xtr_game_frame_width(g);
    if (g->error.kind || pitch < width || pitch > XTR_RACE_MAX_COLUMNS ||
        capacity < (size_t)pitch * xtr_game_frame_height(g) ||
        ((pitch != width || format != XTR_PIXEL_ARGB) && (!g->racing || !g->renderer.canvas.pixels))) return false;
    if (setjmp(g->unwind)) return false;
    if (!g->racing) xtr_frontend_live_compose(&g->front, screen);
    else {
        const XtrRacePresentResult result = g->renderer.canvas.pixels ?
            xtr_race_present_draw_format(&g->storage, &g->race_art, g->renderer.canvas, g->palette, screen, pitch, format) :
            xtr_race_present_draw(&g->storage, &g->race_art, g->indices, g->indexed_bytes, g->palette, screen);
        require_present(g, result);
    }
    return true;
}

bool xtr_game_compose(XtrGame *g, uint32_t screen[XTR_CHUNKY_PIXELS])
{
    return xtr_game_compose_frame(g, screen, XTR_CHUNKY_PIXELS);
}

#ifdef __amigaos__
XtrRtgResult xtr_game_present_rgb(XtrGame *g, uint32_t *screen, unsigned pitch, size_t capacity,
                                  uint8_t *scratch, size_t scratch_bytes, XtrPixelFormat format, uint32_t *retained_sky)
{
    if (g->error.kind) return XTR_RTG_ERROR;
    const XtrRaceCanvas canvas = g->renderer.canvas;
    if (!g->racing || xtr_game_paused(g) || !xtr_render_can_draw_rgb(&g->renderer) ||
        pitch < canvas.output_width || pitch > XTR_RACE_MAX_COLUMNS || canvas.output_height > XTR_RACE_MAX_ROWS ||
        capacity < (size_t)pitch * canvas.output_height ||
        scratch_bytes < (size_t)xtr_race_canvas_pitch(&canvas) * canvas.rows)
        return XTR_RTG_INDEXED;

    if (setjmp(g->unwind)) return XTR_RTG_ERROR;
    uint32_t gradient[XTR_RACE_MAX_ROWS];
    XtrRaceRgb rgb = {.pixels = screen, .gradient = gradient, .retained_sky = retained_sky,
                     .width = canvas.columns, .pitch = pitch, .height = canvas.output_height};
    xtr_race_present_rgb_init(&rgb, &g->storage, canvas, g->palette, format);
    if (!xtr_road_prepare_colours(&g->renderer.road_colours, rgb.colours)) return XTR_RTG_INDEXED;

    const char *error = xtr_render_present_rgb(&g->renderer, render_memory(g), &rgb, scratch);
    if (error) fatal(g, error, XTR_RENDER_VIEWPORTS);
    require_present(g, xtr_race_present_rgb_overlay(&g->storage, &g->race_art, canvas, g->palette, &rgb, format));
    return XTR_RTG_DRAWN;
}
#endif

bool xtr_game_prepare_motion(XtrGame *g, unsigned fraction)
{
    if (g->error.kind) return false;
    if (setjmp(g->unwind)) return false;
    if (g->racing && (!xtr_game_paused(g) || g->renderer.indexed_stale)) {
        const char *error = xtr_render_present(&g->renderer, render_memory(g), fraction);
        if (error) fatal(g, error, XTR_RENDER_VIEWPORTS);
    }
    return true;
}

bool xtr_game_shutdown(XtrGame *g)
{
    if (g->error.kind) return false;
    if (setjmp(g->unwind)) return false;
    shutdown_live(g);
    return true;
}

bool xtr_game_paused(const XtrGame *g) { return g->racing && xtr_storage_peek16(&g->storage, 0x8e151c) == 1; }
bool xtr_game_exited(const XtrGame *g) { return g->frame.pc == XTR_FRONTEND_SHUTDOWN; }

void xtr_game_mix_effects(XtrGame *g, int16_t out[XTR_RACE_PCM_SAMPLES])
{
    xtr_race_audio_mix(&g->audio, &g->storage, g->racing, out);
}

void xtr_game_mix_music(XtrGame *g, int16_t out[XTR_RACE_PCM_SAMPLES])
{
    _Static_assert((int)XTR_RACE_PCM_RATE == (int)XTR_MUSIC_RATE, "PCM and tracker rates must match");
    xtr_music_mix(g->racing ? &g->music : &g->front.theme.player, out, XTR_RACE_PCM_SAMPLES / 2);
}
