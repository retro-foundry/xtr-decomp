#include "race_live.h"
#include "course_service.h"
#include "frontend_startup.h"
#include "menu_ram.h"
#include "race_buffers.h"
#include "race_course.h"
#include "race_driver_notice.h"
#include "race_extra_view.h"
#include "race_lifecycle.h"
#include "race_match_control.h"
#include "race_ram.h"
#include "race_session.h"
#include "race_startup.h"
#include "race_ui_step.h"
#ifdef __amigaos__
#include "amiga_link.h"
#endif

enum {
    RACE_CLEAR_KEYS = 0x8dd8b6, RACE_NOTICE_SET = 0x91ca64, RACE_NOTICE_CLEAR = 0x91cad0,
    RACE_AUDIO_FIELD = 0x91fdb6, RACE_AUDIO_PUBLISH = 0x92010e, RACE_AUDIO_GATE = 0x920300,
    CHUNKY_PROFILE_QUERY = 0x9fb5dc, DISPLAY_TOKEN = 0xdff000,
};

static void fault(XtrRaceLive *r, const char *reason, uint32_t address)
{
    r->program_fault(r->program.memory.context, (XtrRaceProgramFault){reason, address, false});
}

static void require_effect(XtrRaceLive *r, XtrEffectFault error)
{
    if (error.reason) fault(r, error.reason, error.address);
}

static void require_service(XtrRaceLive *r, XtrFrontServiceFault error)
{
    if (error.reason || error.file != XTR_FILE_OK) r->service_fault(r->program.memory.context, &error);
}

static XtrEffectMemory effects(XtrRaceLive *r)
{
    return r->gameplay.effects(r->gameplay.context);
}

static XtrRaceMusicHost music(XtrRaceLive *r)
{
    return (XtrRaceMusicHost){r->program.memory, r->program.audio, r->music};
}

static XtrRaceBuffers buffers(XtrRaceLive *r)
{
    return (XtrRaceBuffers){r->program.memory, r->program.frame, r->services};
}

static XtrLiveCourse course(XtrRaceLive *r)
{
    return (XtrLiveCourse){r->program.memory, r->services};
}

static bool prepare_course(void *ctx)
{
    XtrRaceLive *r = ctx;
    bool loaded = false;
    require_service(r, xtr_race_prepare_course(r->program.frame, course(r), effects(r), r->gameplay.call, &loaded));
    return loaded;
}

static uint32_t reserve_workspace(void *ctx, uint32_t bytes)
{
    XtrRaceLive *r = ctx;
    uint32_t address = 0;
    require_service(r, xtr_race_buffer_reserve_workspace(buffers(r), bytes, &address));
    return address;
}

static void release_workspace(void *ctx)
{
    XtrRaceLive *r = ctx;
    require_service(r, xtr_race_buffer_release_workspace(buffers(r)));
}

static void drain(void *ctx)
{
    XtrRaceLive *r = ctx;
    require_service(r, xtr_race_buffer_drain(buffers(r)));
}

static void enter_display(void *ctx)
{
    XtrRaceLive *r = ctx;
    xtr_race_display_enter(r->program.frame, r->program.memory);
}

static void arm_display(void *ctx)
{
    XtrRaceLive *r = ctx;
    xtr_race_display_arm(r->program.frame, r->program.memory);
}

static void leave_display(void *ctx)
{
    XtrRaceLive *r = ctx;
    xtr_race_display_leave(r->program.frame, r->program.memory);
}

static void leave_music_scene(void *ctx)
{
    XtrRaceLive *r = ctx;
    xtr_race_music_leave_scene(r->program.frame, music(r));
}

static uint8_t *display_span(void *ctx, uint32_t address, uint32_t size)
{
    XtrRaceLive *r = ctx;
    uint8_t *data = xtr_storage_write_span(r->program.storage, address, size);
    if (!data) fault(r, "XTR render data is outside its storage range", r->program.frame->pc);
    return data;
}

static uint32_t work_buffer(void *ctx, uint32_t bytes, bool fast)
{
    XtrRaceLive *r = ctx;
    uint32_t address = 0;
    require_service(r, xtr_race_buffer_work(buffers(r), bytes, fast, &address));
    return address;
}

static XtrDisplayConfig display(XtrRaceLive *r)
{
    XtrEffectMemory m = effects(r);
    m.context = r;
    m.memory = display_span;
    return (XtrDisplayConfig){m, r->program.storage, r->gameplay.palette, work_buffer};
}

static void query_fast(void *ctx, XtrCallbackState *f, uint32_t entry)
{
    XtrRaceLive *r = ctx;
    (void)f;
    r->gameplay.call(r->gameplay.context, entry);
}

static void release_buffer(void *ctx, uint32_t address)
{
    XtrRaceLive *r = ctx;
    require_service(r, xtr_race_buffer_release(buffers(r), address));
}

static void prepare_sound(void *ctx)
{
    XtrRaceLive *r = ctx;
    xtr_race_music_prepare(r->program.frame, music(r));
}

static void stop_sound(void *ctx)
{
    XtrRaceLive *r = ctx;
    xtr_race_music_stop(r->program.frame, music(r));
}

static void record_export(void *ctx, unsigned deferred)
{
    XtrRaceLive *r = ctx;
    r->gameplay.record_export(r->gameplay.context, deferred);
}

static XtrRaceSession session(XtrRaceLive *r)
{
    return (XtrRaceSession){display(r), query_fast, release_buffer, prepare_sound, stop_sound, record_export};
}

static bool hit_phase(void *ctx, XtrCallbackState *f, uint32_t entry, uint32_t continuation)
{
    XtrRaceLive *r = ctx;
    (void)f;
    r->loop.phase(r->loop.context, entry, continuation);
    return true;
}

static void hit_notice(void *ctx, XtrCallbackState *f, XtrEffectMemory m)
{
    XtrRaceLive *r = ctx;
    xtr_race_music_notice(f, music(r), m);
}

void xtr_race_live_bind(XtrRaceLive *r)
{
    r->gameplay.hit = (XtrHitHooks){r, hit_phase, hit_notice};
}

static void return_to_caller(XtrRaceLive *r, bool packed)
{
    r->program.frame->pc = r->loop.pop_continuation(r->loop.context, packed);
}

static bool gameplay(XtrRaceLive *r)
{
    const XtrRaceDispatchResult result = xtr_race_dispatch(&r->gameplay);
    require_effect(r, result.fault);
    switch (result.next) {
    case XTR_RACE_NOT_HANDLED: return false;
    case XTR_RACE_CONTINUE: return true;
    case XTR_RACE_POP_PACKED: return_to_caller(r, true); return true;
    case XTR_RACE_POP_ALIGNED: return_to_caller(r, false); return true;
    }
    return false;
}

static bool live_input_alias(XtrRaceLive *r, XtrCallbackState *f)
{
    /* Retain the original callback aliases for the live profile. The
     * diagnostic runner has its own seeded palette/audio callbacks. */
    switch (f->pc) {
    case 0x91dc80: case 0x91dcc8: {
        const uint16_t offset = (uint16_t)f->d[6];
        if (offset < 0x180 || offset >= 0x1c0 || (offset & 1u)) {
            fault(r, "invalid XTR palette animation entry", f->pc);
            return true;
        }
        const uint32_t source = 4u * xtr_ram_word_index((uint16_t)f->d[1]);
        const uint16_t hi = r->loop.read16(r->loop.context, f->a[0] + source);
        const uint16_t lo = r->loop.read16(r->loop.context, f->a[1] + source);
        r->gameplay.palette[224 + (offset - 0x180) / 2] =
            ((uint32_t)(hi & 0xf00) << 12) | ((uint32_t)(lo & 0xf00) << 8) |
            ((uint32_t)(hi & 0xf0) << 8) | ((uint32_t)(lo & 0xf0) << 4) |
            ((uint32_t)(hi & 0xf) << 4) | (lo & 0xf);
        f->pc += 16;
        return true;
    }
    case 0x91cfba: f->pc = 0x91cfc0; return true;
    case 0x91d09c: f->pc = 0x91d0a2; return true;
    case 0x911ac6: xtr_callback_word(&f->d[1], r->joystick); f->pc = 0x911aca; return true;
    case 0x911b06: xtr_callback_word(&f->d[1], 0); f->pc = 0x911b0a; return true;
    case 0x911b46: f->z = 0; f->pc = 0x911b4e; return true;
    case 0x911c3e: f->z = r->fire; f->pc = 0x911c46; return true;
    default: return false;
    }
}

static const uint8_t *local_controls(const XtrRaceLive *r, XtrEffectMemory mem,
                                     uint8_t scratch[XTR_CONTROL_MAP_BYTES])
{
    if (!r->stock_controls || !(r->input->connected_ports & XTR_PAD_EXTRA_PORTS)) return NULL;
    const uint32_t settings = xtr_ram_read32(mem, 0x8e1f60);
    if (xtr_ram_read32(mem, settings + 0x3e) != XTR_BOOT_INPUT_MAP) return NULL;
    const uint8_t *stored = mem.memory(mem.context, XTR_BOOT_INPUT_MAP, XTR_CONTROL_MAP_BYTES);
    return xtr_local_control_map(stored, r->stock_controls, r->input->connected_ports, scratch);
}

bool xtr_race_live_step(XtrRaceLive *r)
{
    XtrCallbackState *f = r->program.frame;
    const uint32_t entry = f->pc;
    if (entry >= 0x910000 && entry < 0x920000) {
        if (*r->program.racing && live_input_alias(r, f)) return true;
        if (gameplay(r)) return true;
    } else if (entry == XTR_RENDER_VIEWPORTS) {
        return gameplay(r);
    }
    switch (entry) {
#ifdef __amigaos__
    case 0x91bd68: case 0x91be8e:
        xtr_amiga_link_race_controls(effects(r), f->d[6], entry == 0x91be8e);
        return_to_caller(r, true);
        return true;
#endif
    case XTR_RACE_RUNSEG_ENTER: case XTR_RACE_RUNSEG_RETURN: {
        const XtrRaceProgramFault error = entry == XTR_RACE_RUNSEG_ENTER ?
            xtr_race_program_start(&r->program) : xtr_race_program_return(&r->program);
        if (error.reason || error.out_of_memory) r->program_fault(r->program.memory.context, error);
        return true;
    }
    case XTR_RACE_IMAGE_ENTRY: case XTR_RACE_LIFECYCLE_ENTER: case XTR_RACE_LIFECYCLE_RETURN: {
        const XtrRaceLifecycle life = {
            r, prepare_course, enter_display, reserve_workspace, arm_display, leave_music_scene,
            release_workspace, drain, leave_display,
        };
        if (entry == XTR_RACE_LIFECYCLE_RETURN) xtr_race_lifecycle_return(f, r->program.memory, &life);
        else xtr_race_lifecycle_start(f, r->program.memory, &life);
        return true;
    }
    case RACE_CLEAR_KEYS:
        xtr_race_clear_keys(f, effects(r));
        return_to_caller(r, true);
        return true;
    case XTR_RACE_BUFFER_ALLOCATE: case XTR_RACE_BUFFER_RELEASE: case XTR_RACE_BUFFER_DRAIN:
        require_service(r, xtr_race_buffer_step(buffers(r)));
        return true;
    case XTR_RACE_IMPORT_SETTINGS: {
        uint8_t scratch[XTR_CONTROL_MAP_BYTES];
        const XtrEffectMemory mem = effects(r);
        require_effect(r, xtr_race_import_settings(f, mem, local_controls(r, mem, scratch)));
        return_to_caller(r, true);
        return true;
    }
    case XTR_RACE_DEFAULTS:
        xtr_race_session_defaults(f, effects(r));
        return_to_caller(r, true);
        return true;
    case XTR_RACE_ART_SETUP:
        xtr_race_session_bind_art(f, effects(r), query_fast, r);
        return_to_caller(r, true);
        return true;
    case XTR_RACE_BIND_COURSE: require_effect(r, xtr_race_bind_course(f, effects(r))); return true;
    case XTR_RACE_PLACE_GRID: require_effect(r, xtr_race_place_grid(f, effects(r))); return true;
    case XTR_RACE_BUILD_ROSTER:
        require_effect(r, xtr_race_build_roster(f, effects(r)));
        r->gameplay.call(r->gameplay.context, XTR_RACE_STATUS_ART);
        f->a[6] = DISPLAY_TOKEN;
        return_to_caller(r, true);
        return true;
    case XTR_RACE_STATUS_ART: case XTR_RACE_SESSION_BEGIN: case XTR_RACE_SESSION_END: {
        const XtrRaceSession s = session(r);
        if (entry == XTR_RACE_SESSION_BEGIN) {
            uint8_t scratch[XTR_CONTROL_MAP_BYTES];
            require_effect(r, xtr_race_session_start(f, &s, local_controls(r, effects(r), scratch)));
            if (!xtr_race_reserve_scene(r->gameplay.renderer, s.display.memory))
                fault(r, "unable to reserve XTR scene draw list", entry);
        } else if (entry == XTR_RACE_SESSION_END) require_effect(r, xtr_race_session_finish(f, &s));
        else {
            require_effect(r, xtr_race_session_status_art(f, &s));
            return_to_caller(r, false);
        }
        return true;
    }
    case XTR_DISPLAY_CHOOSE_PROFILE: case XTR_DISPLAY_CREATE_WORKSPACE: case XTR_DISPLAY_ALLOCATE_BANKS:
    case XTR_DISPLAY_CLEAR_BANKS: case XTR_DISPLAY_BIND_RASTER: case XTR_DISPLAY_SWAP_BANKS:
    case XTR_DISPLAY_BUILD_SCRATCH: case XTR_DISPLAY_FILL_GRADIENT: case XTR_DISPLAY_BUILD_PROJECTION: {
        const XtrDisplayConfig d = display(r);
        require_effect(r, xtr_display_config_action(f, &d, entry));
        return_to_caller(r, true);
        return true;
    }
    case XTR_RACE_MUSIC_PREPARE: case XTR_RACE_MUSIC_STOP:
        if (entry == XTR_RACE_MUSIC_PREPARE) prepare_sound(r);
        else stop_sound(r);
        return_to_caller(r, entry == XTR_RACE_MUSIC_STOP);
        return true;
    case XTR_RACE_MUSIC_GREEN: case XTR_RACE_MUSIC_TOGGLE: {
        const XtrRaceMusicHost m = music(r);
        const uint32_t invalid = entry == XTR_RACE_MUSIC_GREEN ?
            xtr_race_music_green(f, m) : xtr_race_music_toggle(f, m);
        if (invalid) fault(r, "invalid XTR race music module", invalid);
        return_to_caller(r, false);
        return true;
    }
    case XTR_MATCH_SAMPLE_GRID: case XTR_MATCH_START_CUE: case XTR_MATCH_INSTALL_LIGHTS:
    case XTR_MATCH_RESTORE_LIGHTS: case XTR_MATCH_SHOW_SIGNAL: case XTR_MATCH_CLEAR_SIGNAL:
        if (!xtr_match_start_signal(f, effects(r))) fault(r, "invalid XTR start signal or launch grid", f->pc);
        return_to_caller(r, true);
        return true;
    case XTR_UI_PAUSE_STICK: case XTR_UI_READ_KEY: case XTR_UI_ROW_UP: case XTR_UI_ROW_DOWN:
    case XTR_UI_OPTION_LEFT: case XTR_UI_OPTION_RIGHT: case XTR_UI_OPTION_FIRE:
    case XTR_CAMERA_RESET: case XTR_CAMERA_CYCLE:
    case XTR_CAMERA_ROTATE_LEFT: case XTR_CAMERA_ROTATE_RIGHT:
    case XTR_CAMERA_ZOOM_IN: case XTR_CAMERA_ZOOM_OUT:
    case XTR_CAMERA_PREVIOUS: case XTR_CAMERA_NEXT:
    case XTR_PAUSE_PREVIOUS: case XTR_PAUSE_NEXT: case XTR_PAUSE_TOGGLE: case XTR_PAUSE_EXIT:
    case XTR_UI_PAUSE_OPEN: case XTR_UI_PAUSE_COLORS: case XTR_UI_PAUSE_REFRESH:
    case XTR_UI_HUD: case XTR_UI_BEST_LAP: {
        const XtrDisplayConfig d = display(r);
        require_effect(r, xtr_race_ui_step(f, &d, r->joystick, r->fire));
        return true;
    }
    case XTR_RACE_RENDER_WAIT: xtr_race_begin_render(&r->loop); return true;
    case XTR_RACE_RENDER_RESUME: xtr_race_resume_render(&r->loop); return true;
    case XTR_RACE_FRAME_PUBLISHED:
        if (!xtr_race_finish_publication(&r->loop)) fault(r, "invalid XTR race buffer ring", f->pc);
        return true;
    case RACE_NOTICE_SET: case RACE_NOTICE_CLEAR: {
        const XtrEffectMemory m = effects(r);
        const uint16_t player = (uint16_t)f->d[7];
        uint16_t kind = (uint16_t)f->d[4];
        bool ok;
        if (entry == RACE_NOTICE_SET) {
            xtr_callback_test(f, 16, kind);
            ok = xtr_publish_driver_notice(m, player, kind, (uint16_t)f->d[5], (uint16_t)f->d[6]);
        } else {
            ok = xtr_remove_driver_notice(m, player, &kind);
            if (ok) xtr_callback_test(f, 16, kind);
        }
        if (!ok) fault(r, "invalid Race message player", f->pc);
        return_to_caller(r, false);
        return true;
    }
    case RACE_AUDIO_FIELD: case RACE_AUDIO_PUBLISH: {
        const bool publish = entry == RACE_AUDIO_PUBLISH;
        if (!publish) f->z = !(xtr_menu_read8(r->program.memory, RACE_AUDIO_GATE) & 2);
        if (publish || !f->z) {
            const XtrRaceAudioResult error = publish ? xtr_race_audio_commit(r->program.audio, r->program.storage) :
                                                        xtr_race_audio_schedule(r->program.audio, r->program.storage);
            if (error.error) fault(r, error.error, error.address);
            f->a[6] = DISPLAY_TOKEN;
        }
        return_to_caller(r, false);
        return true;
    }
    case CHUNKY_PROFILE_QUERY:
        f->d[0] = 4;
        return_to_caller(r, false);
        f->pc += 4; /* Skip the displaced original probe. */
        return true;
    case XTR_COURSE_OPEN: case XTR_COURSE_CLOSE: case XTR_COURSE_REGISTER: case XTR_COURSE_PREFERENCES:
    case XTR_COURSE_LOAD_TILES: case XTR_COURSE_LOAD_SOUND: case XTR_COURSE_RELEASE_DATA:
    case XTR_COURSE_RELOCATE_TILES:
        require_service(r, xtr_course_assets_step(course(r), f));
        return true;
    default: return false;
    }
}

void xtr_race_live_stage(XtrRaceLive *r, XtrRaceFieldStage stage)
{
    XtrCallbackState *f = r->program.frame;
    const XtrEffectMemory m = effects(r);
    switch (stage) {
    case XTR_RACE_FIELD_PALETTE: require_effect(r, xtr_effect_tick_palette(f, m, r->gameplay.palette)); break;
    case XTR_RACE_FIELD_EFFECT_SLOT: xtr_race_draw_effect_slot(f, m); break;
    case XTR_RACE_FIELD_COURSE_OBJECTS: require_effect(r, xtr_effect_tick_course_objects(f, m)); break;
    case XTR_RACE_FIELD_TRANSIENTS: require_effect(r, xtr_effect_tick_transients(f, m)); break;
    case XTR_RACE_FIELD_RESULTS: {
        const XtrRaceProgress p = {m, f, r->gameplay.call, r->gameplay.progress};
        xtr_race_progress_results(&p);
        break;
    }
    }
}

void xtr_race_live_input(XtrRaceLive *r, uint8_t controls, bool fire, const uint8_t *keys)
{
    r->joystick = xtr_control_joystick_word(controls);
    r->fire = fire;
    xtr_publish_race_keyboard(effects(r), keys, XTR_CONTROL_KEYS, (controls & XTR_INPUT_ESCAPE) != 0);
}

void xtr_race_live_advance(XtrRaceLive *r, uint8_t controls)
{
    switch (xtr_race_advance(&r->loop, controls, r->program.awaiting_release)) {
    case XTR_RACE_LOOP_WAIT: case XTR_RACE_LOOP_MENU: break;
    case XTR_RACE_LOOP_FRAME: r->program.publish(r->program.memory.context); break;
    case XTR_RACE_LOOP_BROKEN_RING: fault(r, "invalid XTR race buffer ring", r->program.frame->pc); break;
    case XTR_RACE_LOOP_NO_BOUNDARY: fault(r, "XTR Race did not reach a frame boundary", r->program.frame->pc); break;
    }
}
