#include "sdl_run.h"
#include "sdl_view.h"
#include "race_render_live.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #test, SDL_GetError()); exit(1); \
} } while (0)

enum { WIDTH = 32, HEIGHT = 32 };
enum Mode { FIELD_LIMIT, GAME_EXIT, WINDOW_CLOSE, AUDIO_FAILURE, SMOOTH };

typedef struct {
    enum Mode mode;
    unsigned ticks, mixed, shown, shutdown;
    unsigned motion_tick, repeats;
    uint32_t screen[WIDTH * HEIGHT];
    uint64_t first_tick;
} Game;

static void push_key(SDL_Scancode key, bool repeat)
{
    SDL_Event event = {0};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = key;
    event.key.repeat = repeat;
    CHECK(SDL_PushEvent(&event));
}

static bool tick(void *context, const XtrInputFrame *input, XtrSdlRunState *state)
{
    Game *game = context;
    CHECK(game->ticks == game->mixed);
    ++game->ticks;
    if (game->ticks == 1) game->first_tick = SDL_GetTicks();
    if (game->mode == WINDOW_CLOSE) {
        SDL_Event event = {0};
        event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        CHECK(SDL_PushEvent(&event));
    }
    if (game->mode == SMOOTH) {
        CHECK(input->pressed_key == (game->ticks == 2 ? xtr_sdl_raw_key(SDL_SCANCODE_A) : 0));
        return true;
    }
    if (game->mode != FIELD_LIMIT) {
        state->exited = game->mode == GAME_EXIT;
        return true;
    }
    switch (game->ticks) {
    case 1:
        CHECK(input->pressed_key == xtr_sdl_raw_key(SDL_SCANCODE_I));
        push_key(SDL_SCANCODE_A, false);
        break;
    case 2:
        CHECK(input->pressed_key == xtr_sdl_raw_key(SDL_SCANCODE_A));
        state->racing = true;
        state->race_frames = 1;
        break;
    case 3: /* Duplicate race field should not present. */
        CHECK(input->pressed_key == 0);
        break;
    case 4: state->paused = true; break; /* Same race field but updated pause UI. */
    case 5: state->racing = state->paused = false; break;
    default: CHECK(false); break;
    }
    return true;
}

static bool mix(void *context, int16_t *effects, int16_t *music)
{
    Game *game = context;
    CHECK(game->ticks == game->mixed + 1);
    ++game->mixed;
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) {
        effects[i] = i % 2 ? INT16_MAX : INT16_MIN;
        music[i] = i % 2 ? 1 : -1;
    }
    return game->mode != AUDIO_FAILURE;
}

static XtrSdlFrame compose(void *context)
{
    Game *game = context;
    CHECK(game->mixed == game->ticks);
    CHECK(game->mode != FIELD_LIMIT || game->ticks != 3);
    ++game->shown;
    return (XtrSdlFrame){game->screen, WIDTH, HEIGHT, WIDTH};
}

static bool shutdown(void *context)
{
    Game *game = context;
    ++game->shutdown;
    return true;
}

static XtrSdlFrame compose_motion(void *context, unsigned fraction)
{
    Game *game = context;
    CHECK(fraction <= XTR_RACE_BLEND_ONE);
    CHECK(game->ticks && game->mixed == game->ticks);
    if (game->motion_tick == game->ticks) ++game->repeats;
    game->motion_tick = game->ticks;
    if (!game->shown) push_key(SDL_SCANCODE_A, false);
    return compose(context);
}

static bool motion_canvas(void *context, unsigned columns, unsigned rows)
{
    (void)context;
    CHECK(columns >= WIDTH && rows >= HEIGHT);
    return true;
}

static unsigned exercise_smooth(bool fixed, unsigned hz)
{
    Game game = {.mode = SMOOTH};
    const XtrSdlRunHooks hooks = {
        .context = &game, .state = {.race_frames = 1, .racing = true},
        .tick = tick, .audio = mix, .compose = compose, .shutdown = shutdown,
        .aspect = {XTR_ASPECT_AUTO, 0, 0},
        .set_canvas = motion_canvas, .compose_motion = compose_motion,
        .fixed_render_rate = fixed, .render_hz = hz,
    };
    const XtrSdlRunResult result = xtr_sdl_run(&hooks, 320, 256, 26);
    CHECK(result.status == XTR_SDL_RUN_OK && game.ticks == 26 && game.mixed == 26);
    CHECK(game.repeats > 0);
    CHECK(!game.shutdown);
    return game.shown;
}

static void exercise_pacer(void)
{
    const XtrDisplayRate rates[] = {{60, 1}, {144, 1}, {240, 1}, {360, 1}, {60000, 1001}};
    XtrPresentClock clock;
    for (unsigned i = 0; i < sizeof rates / sizeof *rates; ++i) {
        const XtrDisplayRate rate = rates[i];
        xtr_present_clock_reset(&clock, 10, rate);
        for (unsigned frame = 1; frame <= rate.numerator; ++frame) {
            xtr_present_clock_advance(&clock, clock.next);
            CHECK(clock.next == 10 + (uint64_t)frame * XTR_NS_PER_SECOND * rate.denominator / rate.numerator);
        }
    }
    const uint64_t late = clock.next + 99999999;
    xtr_present_clock_advance(&clock, late);
    CHECK(clock.next > late && clock.next <= late + clock.whole + 1);
    xtr_present_clock_reset(&clock, late, (XtrDisplayRate){0, 1});
    xtr_present_clock_advance(&clock, late + 5);
    CHECK(!clock.rate && clock.next == late);
}

static void exercise(enum Mode mode, unsigned shown, unsigned shutdowns)
{
    Game game = {0};
    game.mode = mode;
    const XtrSdlRunHooks hooks = {&game, {0}, tick, mix, compose, shutdown};
    if (mode == FIELD_LIMIT) {
        push_key(SDL_SCANCODE_Z, true); /* Repeat isn't an edge. */
        push_key(SDL_SCANCODE_UNKNOWN, false);
        push_key(SDL_SCANCODE_I, false);
        push_key(SDL_SCANCODE_P, false);
    }
    const XtrSdlRunResult result = xtr_sdl_run(&hooks, WIDTH, HEIGHT, mode == FIELD_LIMIT ? 5 : 0);
    CHECK(result.status == (mode == AUDIO_FAILURE ? XTR_SDL_RUN_GAME_ERROR : XTR_SDL_RUN_OK));
    CHECK(game.ticks == (mode == FIELD_LIMIT ? 5 : 1) && game.mixed == game.ticks);
    CHECK(game.shown == shown && game.shutdown == shutdowns);
    CHECK(SDL_WasInit(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD) == 0);
    if (mode == FIELD_LIMIT) CHECK(SDL_GetTicks() - game.first_tick >= 75);
}

typedef struct { unsigned tick, columns, rows, uploads; } Resize;

static bool resize_tick(void *context, const XtrInputFrame *input, XtrSdlRunState *state)
{
    (void)input;
    Resize *run = context;
    int count;
    SDL_Window **windows = SDL_GetWindows(&count);
    CHECK(windows && count == 1);
    ++run->tick;
    if (run->tick == 1) {
        int width, height;
        CHECK(SDL_GetWindowSizeInPixels(windows[0], &width, &height));
        const XtrDisplayRect menu = xtr_aspect_fit_ui(320, 256, width, height);
        CHECK(menu.y == 0 && menu.height == height);
        CHECK(SDL_SetWindowSize(windows[0], 1731, 469));
    }
    if (run->tick == 3) CHECK(SDL_SetWindowSize(windows[0], 640, 700));
    SDL_free(windows);
    state->racing = true;
    state->race_frames = 1; /* Still re-present after a resize. */
    return true;
}

static bool resized(void *context, unsigned columns, unsigned rows)
{
    Resize *run = context;
    run->columns = columns;
    run->rows = rows ? rows : 256;
    return true;
}

static XtrSdlFrame resize_compose(void *context)
{
    static uint32_t pixels[1744 * 768];
    Resize *run = context;
    CHECK(run->columns && run->columns <= 4096);
    const unsigned pitch = (run->columns + 15u) & ~15u;
    CHECK((size_t)pitch * run->rows <= sizeof pixels / sizeof *pixels);
    if (run->tick == 2) CHECK(run->columns == 1731 && run->rows == 469);
    if (run->tick == 4) CHECK(run->columns == 640 && run->rows == 512);
    ++run->uploads;
    return (XtrSdlFrame){pixels, run->columns, run->rows, pitch};
}

static bool resize_mix(void *context, int16_t *effects, int16_t *music)
{
    (void)context;
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) effects[i] = music[i] = 0;
    return true;
}

typedef struct { Resize size; int before_w, before_h; } Fullscreen;

static bool fullscreen_tick(void *context, const XtrInputFrame *input, XtrSdlRunState *state)
{
    (void)state;
    Fullscreen *run = context;
    CHECK(!input->pressed_key); /* F11 is a window shortcut, never Amiga input. */
    int count, w, h;
    SDL_Window **windows = SDL_GetWindows(&count);
    CHECK(windows && count == 1 && SDL_GetWindowSizeInPixels(windows[0], &w, &h));
    const bool full = (SDL_GetWindowFlags(windows[0]) & SDL_WINDOW_FULLSCREEN) != 0;
    switch (++run->size.tick) {
    case 1:
        CHECK(!full);
        run->before_w = w;
        run->before_h = h;
        push_key(SDL_SCANCODE_F11, false);
        break;
    case 2:
        CHECK(full && w > run->before_w && h > run->before_h);
        CHECK(run->size.columns == (unsigned)w && run->size.rows == (unsigned)h);
        push_key(SDL_SCANCODE_F11, true);
        break;
    case 3: {
        CHECK(full);
        /* On the dummy 1024x768 desktop the old 2x picture left the
           bottom row black, even though the window was fullscreen. */
        CHECK(xtr_aspect_fit_ui(320, 256, w, h).height < h);
        SDL_Surface *image = SDL_RenderReadPixels(SDL_GetRenderer(windows[0]), NULL);
        Uint8 red, green, blue, alpha;
        CHECK(image && SDL_ReadSurfacePixel(image, w / 2, h - 1, &red, &green, &blue, &alpha));
        CHECK(red == 0x5b && green == 0xa7 && blue == 0x32);
        SDL_DestroySurface(image);
        push_key(SDL_SCANCODE_F11, false);
        break;
    }
    case 4:
        CHECK(!full && w == run->before_w && h == run->before_h);
        CHECK(run->size.columns == (unsigned)w && run->size.rows == (unsigned)h);
        break;
    }
    SDL_free(windows);
    return true;
}

static XtrSdlFrame fullscreen_compose(void *context)
{
    (void)context;
    static uint32_t pixels[320 * 256];
    for (unsigned i = 0; i < sizeof pixels / sizeof *pixels; ++i) pixels[i] = 0xff5ba732;
    return (XtrSdlFrame){pixels, 320, 256, 320};
}

static bool fullscreen_canvas(void *context, unsigned columns, unsigned rows)
{
    return resized(&((Fullscreen *)context)->size, columns, rows);
}

static void exercise_fullscreen(void)
{
    Fullscreen run = {0};
    const XtrSdlRunHooks hooks = {
        .context = &run, .tick = fullscreen_tick, .audio = resize_mix, .compose = fullscreen_compose,
        .aspect = {XTR_ASPECT_AUTO, 0, 0}, .set_canvas = fullscreen_canvas,
    };
    const XtrSdlRunResult result = xtr_sdl_run(&hooks, 320, 256, 4);
    CHECK(result.status == XTR_SDL_RUN_OK && run.size.tick == 4);
}

static void exercise_wide(void)
{
    XtrAspect aspect;
    CHECK(xtr_aspect_parse("43:18", &aspect) && xtr_aspect_columns(aspect, 3440, 1440) == 612);
    XtrDisplayRect fit = xtr_aspect_fit(aspect, 3440, 1440);
    CHECK(fit.width == 3440 && fit.height == 1440 && !fit.x && !fit.y);
    CHECK(xtr_aspect_parse("6016:1080", &aspect) && xtr_aspect_columns(aspect, 6016, 1080) == 1428);
    CHECK(xtr_aspect_parse("64:1", &aspect) && xtr_aspect_columns(aspect, 100, 100) == 16384);
    CHECK(xtr_aspect_parse("65:1", &aspect) && !xtr_aspect_columns(aspect, 100, 100));
    CHECK(!xtr_aspect_parse("16:0", &aspect) && !xtr_aspect_parse("4294967296:1", &aspect));
    fit = xtr_aspect_fit_ui(320, 256, 1365, 768);
    CHECK(fit.width == 640 && fit.height == 512 && fit.x == 362 && fit.y == 128);
    fit = xtr_aspect_fit_picture(320, 256, 2560, 1440, true);
    CHECK(fit.width == 1800 && fit.height == 1440 && fit.x == 380 && !fit.y);
    fit = xtr_aspect_fit_picture(320, 256, 2560, 1440, false);
    CHECK(fit.width == 1280 && fit.height == 1024 && fit.x == 640 && fit.y == 208);
    fit = xtr_aspect_fit_ui(320, 256, 200, 239);
    CHECK(fit.width == 160 && fit.height == 128 && fit.x == 20 && fit.y == 55);
    fit = xtr_aspect_fit_ui(1811, 679, 1100, 500);
    CHECK(fit.width == 905 && fit.height == 339 && fit.source_width == 1810 && fit.source_height == 678);
    CHECK(xtr_aspect_parse("16:9", &aspect));
    fit = xtr_aspect_startup_window(aspect, 320, 256, 1366, 768);
    CHECK(fit.width == 910 && fit.height == 512);
    fit = xtr_aspect_startup_window(aspect, 320, 256, 2528, 1328);
    CHECK(fit.width == 1820 && fit.height == 1024);
    CHECK(xtr_aspect_parse("original", &aspect));
    fit = xtr_aspect_startup_window(aspect, 320, 256, 1366, 768);
    CHECK(fit.width == 640 && fit.height == 512);
    CHECK(xtr_aspect_parse("64:1", &aspect));
    fit = xtr_aspect_startup_window(aspect, 320, 256, 1366, 768);
    CHECK(fit.width == 1366 && fit.height == 256);
    Resize resize = {0};
    const XtrSdlRunHooks hooks = {&resize, {0}, resize_tick, resize_mix, resize_compose, NULL,
                                 {XTR_ASPECT_AUTO, 0, 0}, resized};
    const XtrSdlRunResult result = xtr_sdl_run(&hooks, 320, 256, 4);
    CHECK(result.status == XTR_SDL_RUN_OK && resize.uploads == 3);
}

int main(void)
{
    exercise_pacer();
    CHECK(SDL_Init(SDL_INIT_EVENTS));
    exercise(FIELD_LIMIT, 4, 0);
    exercise(GAME_EXIT, 1, 0);
    exercise(WINDOW_CLOSE, 1, 1);
    exercise(AUDIO_FAILURE, 0, 0);
    exercise_wide();
    exercise_fullscreen();
    const unsigned automatic = exercise_smooth(false, 0);
    const unsigned fast = exercise_smooth(true, 240);
    const unsigned uncapped = exercise_smooth(true, 0);
    CHECK(automatic >= 27 && automatic <= 32);
    CHECK(fast > 75 && fast <= 124 && uncapped > fast);
    printf("In 500 ms with 26 game ticks and audio mixes: %u auto, %u at 240 Hz, %u uncapped draws\n",
           automatic, fast, uncapped);
    SDL_Quit();
    return 0;
}
