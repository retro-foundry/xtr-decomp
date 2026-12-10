#include "race_ui_step.h"
#include "race_extra_view.h"
#include "race_hud.h"
#include "race_ram.h"

static void return_to_caller(XtrCallbackState *f, XtrEffectMemory m)
{
    f->pc = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
}

static void read_key(XtrCallbackState *f, XtrEffectMemory m, uint16_t joystick, bool fire)
{
    const XtrRaceKey key = xtr_poll_race_key(m, joystick, fire);
    f->d[0] = key.raw_key;
    if (key.used_stick) f->x = 0;
    if (key.routed) {
        f->a[0] = key.target;
        xtr_callback_test(f, 32, key.target);
    } else {
        xtr_callback_test(f, 16, 0);
    }
    if (key.target) f->pc = key.target;
    else return_to_caller(f, m);
}

static bool camera_option(uint32_t entry)
{
    switch (entry) {
    case XTR_CAMERA_RESET: case XTR_CAMERA_CYCLE:
    case XTR_CAMERA_ROTATE_LEFT: case XTR_CAMERA_ROTATE_RIGHT:
    case XTR_CAMERA_ZOOM_IN: case XTR_CAMERA_ZOOM_OUT:
    case XTR_CAMERA_PREVIOUS: case XTR_CAMERA_NEXT: return true;
    default: return false;
    }
}

static XtrEffectFault change_camera(XtrCallbackState *f, const XtrDisplayConfig *display, uint32_t entry)
{
    const XtrEffectMemory m = display->memory;
    const XtrCameraChange change = xtr_change_extra_view(m, (XtrCameraOption)entry, xtr_ram_read16(m, 0x912c16) != 0);
    if (change == XTR_CAMERA_BAD_SOURCE) return (XtrEffectFault){"invalid XTR camera driver order", entry};
    if (change != XTR_CAMERA_UNCHANGED && xtr_extra_view_enabled(m)) {
        XtrExtraView view;
        if (!xtr_update_extra_view(m, &view)) return (XtrEffectFault){"invalid XTR pause camera points", entry};
    }
    if (change == XTR_CAMERA_RELAYOUT) {
        xtr_ram_write32(m, 0x8e146a, xtr_ram_read32(m, 0x8dce92));
        return xtr_display_refresh(f, display);
    }
    return_to_caller(f, m);
    return (XtrEffectFault){0};
}

static XtrEffectFault change_option(XtrCallbackState *f, const XtrDisplayConfig *display)
{
    const XtrEffectMemory m = display->memory;
    const uint32_t table = f->pc == XTR_UI_OPTION_LEFT ? XTR_PAUSE_LEFT :
                           f->pc == XTR_UI_OPTION_RIGHT ? XTR_PAUSE_RIGHT : XTR_PAUSE_FIRE;
    uint16_t row;
    const uint32_t handler = xtr_pause_option(m, table, &row);
    if (camera_option(handler)) return change_camera(f, display, handler);
    if (handler == XTR_PAUSE_TOGGLE || handler == XTR_PAUSE_EXIT) {
        xtr_callback_word(&f->d[0], row);
        f->a[0] = handler;
        xtr_callback_test(f, 32, handler);
        f->pc = handler;
        return (XtrEffectFault){0};
    }
    if (handler && xtr_change_pause_option(m, handler) == XTR_PAUSE_REPROJECT) {
        const XtrEffectFault fault = xtr_display_build_projection(f, m);
        if (fault.reason) return fault;
    }
    return_to_caller(f, m);
    return (XtrEffectFault){0};
}

static void toggle_pause(XtrCallbackState *f, XtrEffectMemory m)
{
    const XtrPauseToggle change = xtr_toggle_pause(m);
    if (change.action == XTR_PAUSE_NO_CHANGE) {
        xtr_callback_test(f, 16, change.edge);
        return_to_caller(f, m);
        return;
    }
    xtr_callback_word(&f->d[0], change.active);
    if (change.action == XTR_PAUSE_OPEN) {
        f->pc = XTR_UI_PAUSE_OPEN;
    } else {
        /* The SDL field has settled, so only restore the saved colours. */
        xtr_callback_word(&f->d[1], xtr_ram_read16(m, 0x91b30a));
        f->pc = XTR_UI_PAUSE_COLORS;
    }
}

bool xtr_race_update_hud(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrHudUpdate update;
    if (!xtr_update_race_hud(m, &update)) return false;
    /* The caller needs the roster loop exit and final CLR flags. */
    f->a[4] = update.next_car;
    if (update.arena) f->a[6] = 0xdff000;
    f->d[6] = update.car_count;
    f->d[7] |= 0xffffu;
    f->x = 0;
    xtr_callback_test(f, 16, 0);
    return true;
}

bool xtr_race_update_best_lap(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrBestLapStrip strip;
    if (!xtr_update_best_lap_strip(m, &strip)) return false;
    f->a[5] = strip.end;
    f->a[2] = strip.last_source;
    f->a[1] = strip.last_destination;
    f->d[0] = (strip.arena ? f->d[0] & 0xffff0000u : 0) | strip.last_glyph;
    f->d[3] = 0x60;
    f->d[4] = 0x640;
    f->d[5] |= 0xffffu;
    if (!strip.arena) {
        f->a[0] = 0x8e1471;
        f->d[6] |= 0xffffu;
        f->x = 0;
    }
    xtr_callback_test(f, 8, strip.last_pixel);
    return true;
}

XtrEffectFault xtr_race_ui_step(XtrCallbackState *f, const XtrDisplayConfig *display, uint16_t stick, bool fire)
{
    const XtrEffectMemory m = display->memory;
    if (camera_option(f->pc)) return change_camera(f, display, f->pc);
    switch (f->pc) {
    case XTR_UI_PAUSE_STICK:
        f->d[0] = xtr_pause_stick(stick);
        f->x = 0;
        xtr_callback_test(f, 16, 1);
        break;
    case XTR_UI_READ_KEY:
        read_key(f, m, stick, fire);
        return (XtrEffectFault){0};
    case XTR_UI_ROW_UP: case XTR_UI_ROW_DOWN:
        xtr_select_pause_row(m, f->pc == XTR_UI_ROW_UP ? -1 : 1);
        break;
    case XTR_UI_OPTION_LEFT: case XTR_UI_OPTION_RIGHT: case XTR_UI_OPTION_FIRE:
        return change_option(f, display);
    case XTR_PAUSE_PREVIOUS: case XTR_PAUSE_NEXT:
        xtr_change_pause_option(m, f->pc);
        break;
    case XTR_PAUSE_TOGGLE:
        toggle_pause(f, m);
        return (XtrEffectFault){0};
    case XTR_PAUSE_EXIT:
        xtr_callback_test(f, 16, xtr_request_race_exit(m));
        break;
    case XTR_UI_PAUSE_OPEN:
        xtr_callback_test(f, 32, xtr_open_pause_menu(m));
        break;
    case XTR_UI_PAUSE_COLORS:
        xtr_restore_pause_colors(m);
        f->a[0] = 0x91f56a;
        xtr_callback_test(f, 16, xtr_ram_read16(m, 0x91f57c));
        f->pc = XTR_UI_PAUSE_REFRESH;
        return (XtrEffectFault){0};
    case XTR_UI_PAUSE_REFRESH:
        return xtr_display_refresh(f, display);
    case XTR_UI_HUD:
        if (!xtr_race_update_hud(f, m)) return (XtrEffectFault){"invalid XTR race HUD roster", f->pc};
        break;
    case XTR_UI_BEST_LAP:
        if (!xtr_race_update_best_lap(f, m)) return (XtrEffectFault){"invalid XTR best-lap summary strip", f->pc};
        break;
    default: return (XtrEffectFault){"invalid XTR race UI entry", f->pc};
    }
    return_to_caller(f, m);
    return (XtrEffectFault){0};
}
