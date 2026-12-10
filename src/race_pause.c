#include "race_pause.h"
#include "race_display_config.h"
#include "race_extra_view.h"

#include <string.h>

enum {
    PAUSE_STATE = 0x8e151c, PREVIOUS_STATE = 0x8e151e, DRAW_PENDING = 0x91bf50,
    EXIT_STATE = 0x8e1506, OLD_DISPLAY_LIST = 0x8dce92, RESTORE_DISPLAY_LIST = 0x8e146a,
    SCAN_KEY = 0x8dd8d6, PENDING_KEY = 0x912c1a, LAST_KEY = 0x912c1c,
    COOLDOWN = 0x912c14, KEY_EDGE = 0x912c16, PAUSE_DELAY = 0x912c18,
    ACTIVE_KEYS = 0x913154, PAUSED_KEYS = 0x9132f4, STICK_KEYS = 0x913494,
    PAGE_TEXT = 0x90d70e, PAGE_KEYS = 0x912bb4, PAUSE_PALETTE = 0x90cef0, RACE_PALETTE = 0x91f574,
    CAMERA_HEIGHT = 0x8e1436, HORIZON = 0x8e1438, PANORAMA = 0x8e143a, FRAME_CAP = 0x8e14b4,
    TALL = 0x8e1432, VIEW_HEIGHT = 0x8e142a, PROFILE = 0x8df6e4,
    VIEWS = 0x8e141c, EXTRA_VIEW = 0x8e1ecc, PROFILE_TYPE = 0x8e143e, PROFILES = 0x8dfa68,
    LINK_OFFSET = 0x8e1416, FIRST_DRIVER = 0x8e1418, DUST_MODE = 0x8dfa70,
    CARS = 0x8e16da, CAR_BYTES = 0xe2, DUST_POINTER = 0x16, DUST = 0x902372,
    MENU_PAGES = 8, FIRST_ROW = 1, LAST_ROW = 6, EMPTY_ROW = 2,
};

static uint8_t *at(XtrEffectMemory m, uint32_t address, uint32_t size)
{
    return m.memory(m.context, address, size);
}

static uint16_t word(XtrEffectMemory m, uint32_t address)
{
    const uint8_t *p = at(m, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(XtrEffectMemory m, uint32_t address)
{
    return (uint32_t)word(m, address) << 16 | word(m, address + 2);
}

static void set_word(XtrEffectMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = at(m, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(XtrEffectMemory m, uint32_t address, uint32_t value)
{
    set_word(m, address, (uint16_t)(value >> 16));
    set_word(m, address + 2, (uint16_t)value);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static uint32_t option_text(uint32_t base, uint16_t value)
{
    const int32_t mode = signed_word(value);
    return mode < 0 ? base - 32 : mode > 0 ? base + 32 : base;
}

void xtr_pause_display_cells(XtrPauseDisplay display, XtrPauseTextByte read, const void *context,
                             uint8_t out[XTR_PAUSE_ROWS][XTR_PAUSE_COLUMNS])
{
    memset(out, 0, XTR_PAUSE_ROWS * XTR_PAUSE_COLUMNS);
    if (!display.text) return;
    for (unsigned row = 0; row < XTR_PAUSE_ROWS; ++row) {
        uint32_t line = display.text + row * XTR_PAUSE_COLUMNS;
        const char *replacement = NULL;
        if (display.page == 1 && row == 6) replacement = "       SCREEN MODE : SDL3";
        if (display.page == 2 && row >= 3 && row <= 6) {
            static const char *const lines[] = {"     INTEGER PIXEL SCALING",
                                               "     RESIZE THE SDL WINDOW", " ", " "};
            replacement = lines[row - 3];
        }
        if (display.page == 3) {
            switch (row) {
            case 3: line = 0x91d814u + ((display.panorama & 0x8000u) ? 32u : 0u); break;
            case 4: line = option_text(0x91d8b4, display.dust); break;
            case 5:
                if (display.race_type & 0x8000u) replacement = "     KILL DISPLAY UNAVAILABLE";
                else line = option_text(0x91d914, display.laps);
                break;
            case 6: replacement = "      DITHERING: AMIGA ONLY"; break;
            }
        }
        if (display.page == 4 && row == 3)
            line = !display.camera ? 0x91d954u : (display.camera_mode & 0x8000u) ? 0x91d974u : 0x91d994u;

        for (unsigned col = 0; col < XTR_PAUSE_COLUMNS; ++col) {
            uint8_t ch = replacement ? (uint8_t)(*replacement ? *replacement++ : ' ') : read(context, line + col);
            if (display.page == 1 && row == 5) {
                if (col == 19 || col == 20) {
                    const unsigned fps = display.fps > 99 ? 99 : display.fps;
                    ch = (uint8_t)('0' + (col == 19 ? fps / 10 : fps % 10));
                } else if (col == 25 || col == 26) {
                    const unsigned cap = display.frame_cap < 1 ? 1 : display.frame_cap > 5 ? 5 : display.frame_cap;
                    ch = read(context, 0x91d808u + 2 * cap + col - 25);
                }
            }
            if (!ch) return;
            out[row][col] = ch;
        }
    }
}

uint8_t xtr_pause_stick(uint16_t joystick)
{
    const bool right = (joystick & 2u) != 0;
    const bool left = !right && (joystick & 0x200u);
    const unsigned horizontal = right ? 2 : left ? 1 : 0;
    const bool down = right != ((joystick & 1u) != 0);
    const bool up = left != ((joystick & 0x100u) != 0);
    return (uint8_t)(horizontal + (down ? 8 : up ? 4 : 0));
}

XtrRaceKey xtr_poll_race_key(XtrEffectMemory m, uint16_t joystick, bool fire)
{
    XtrRaceKey key = {0};
    const bool paused = word(m, PAUSE_STATE) == 1;
    uint16_t raw = 0;
    set_word(m, KEY_EDGE, 0);
    if (paused) {
        raw = *at(m, STICK_KEYS + xtr_pause_stick(joystick), 1);
        key.used_stick = true;
        if (!raw && fire) raw = 0x44;
    }
    if (!raw) {
        raw = word(m, PENDING_KEY);
        set_word(m, PENDING_KEY, 0);
        if (!raw) raw = *at(m, SCAN_KEY, 1);
    }
    key.raw_key = raw;
    uint8_t *last = at(m, LAST_KEY, 1);
    if ((uint8_t)raw != *last) {
        set_word(m, KEY_EDGE, 1);
        set_word(m, COOLDOWN, 5);
        *last = (uint8_t)raw;
        if (!*last) return key;
    } else {
        if (!raw) return key;
        if (signed_word(word(m, COOLDOWN)) < 0) set_word(m, COOLDOWN, 5);
    }
    key.routed = true;
    key.target = longword(m, (paused ? PAUSED_KEYS : ACTIVE_KEYS) + 4u * raw);
    return key;
}

XtrPauseToggle xtr_toggle_pause(XtrEffectMemory m)
{
    XtrPauseToggle result = {.edge = word(m, KEY_EDGE)};
    if (!result.edge) return result;
    result.active = word(m, PREVIOUS_STATE);
    set_word(m, PREVIOUS_STATE, word(m, PAUSE_STATE));
    set_word(m, PAUSE_STATE, result.active);
    if (result.active == 1) {
        set_word(m, DRAW_PENDING, 1);
        result.action = XTR_PAUSE_OPEN;
    } else {
        set_long(m, RESTORE_DISPLAY_LIST, longword(m, OLD_DISPLAY_LIST));
        result.action = XTR_PAUSE_RESUME;
    }
    return result;
}

bool xtr_request_race_exit(XtrEffectMemory m)
{
    if (!word(m, KEY_EDGE)) return false;
    set_word(m, EXIT_STATE, 1);
    return true;
}

static uint32_t select_page(XtrEffectMemory m, unsigned page)
{
    set_word(m, XTR_PAUSE_PAGE, (uint16_t)page);
    set_long(m, XTR_PAUSE_TEXT, longword(m, PAGE_TEXT + 4u * page));
    uint32_t target = 0;
    for (unsigned i = 0; i < 3; ++i) {
        target = longword(m, PAGE_KEYS + 12u * page + 4u * i);
        set_long(m, XTR_PAUSE_LEFT + 4u * i, target);
    }
    return target;
}

uint32_t xtr_open_pause_menu(XtrEffectMemory m)
{
    const uint32_t target = select_page(m, 0);
    for (unsigned i = 0; i < 3; ++i)
        set_word(m, PAUSE_PALETTE + 2 * i, word(m, RACE_PALETTE + 4 * i));
    set_word(m, PAUSE_DELAY, 24);
    set_word(m, XTR_PAUSE_ROW, 1);
    return target;
}

void xtr_restore_pause_colors(XtrEffectMemory m)
{
    for (unsigned i = 0; i < 3; ++i)
        set_word(m, RACE_PALETTE + 4 * i, word(m, PAUSE_PALETTE + 2 * i));
}

static bool option_available(XtrEffectMemory m, uint32_t option)
{
    switch (option) {
    case XTR_PAUSE_PREVIOUS: case XTR_PAUSE_NEXT:
    case XTR_PAUSE_TOGGLE: case XTR_PAUSE_EXIT:
    case 0x911e86: // Panorama
    case 0x911ed4: case 0x911f02: case 0x911f2e: // Frame cap
    case 0x9120e2: case 0x912118: case 0x91214e: // Camera height
    case 0x9121ac: case 0x9121ec: case 0x912232: // Horizon
    case 0x9124de: // Dust
    case XTR_CAMERA_RESET: case XTR_CAMERA_CYCLE:
    case XTR_CAMERA_ROTATE_LEFT: case XTR_CAMERA_ROTATE_RIGHT:
    case XTR_CAMERA_ZOOM_IN: case XTR_CAMERA_ZOOM_OUT:
    case XTR_CAMERA_PREVIOUS: case XTR_CAMERA_NEXT:
        return true;
    case XTR_PAUSE_LAP_ACTION:
        return !(word(m, XTR_PAUSE_RACE_TYPE) & 0x8000u);
    default:
        return false;
    }
}

static uint32_t read_option(XtrEffectMemory m, uint32_t table, unsigned row)
{
    return longword(m, longword(m, table) + 4u * row);
}

void xtr_select_pause_row(XtrEffectMemory m, int direction)
{
    if (!word(m, KEY_EDGE)) return;
    const int row = word(m, XTR_PAUSE_ROW);
    int next = row + direction;
    if (next == EMPTY_ROW) next += direction;
    if (next >= FIRST_ROW && next <= LAST_ROW && option_available(m, read_option(m, XTR_PAUSE_FIRE, (unsigned)next)))
        set_word(m, XTR_PAUSE_ROW, (uint16_t)next);
}

uint32_t xtr_pause_option(XtrEffectMemory m, uint32_t table, uint16_t *row)
{
    *row = word(m, XTR_PAUSE_ROW);
    if (*row < FIRST_ROW || *row > LAST_ROW) return 0;
    const uint32_t option = read_option(m, table, *row);
    return option_available(m, option) ? option : 0;
}

static XtrPauseAction adjust_projection(XtrEffectMemory m, uint32_t option)
{
    const bool height = option <= 0x91214e;
    const uint32_t setting = height ? CAMERA_HEIGHT : HORIZON;
    const uint32_t offset = height ? 2 : 0;
    const bool half_horizon = !height && word(m, TALL);
    int32_t value;
    if (option == 0x91214e || option == 0x912232) {
        const unsigned views = word(m, VIEWS);
        if (!views) return XTR_PAUSE_NO_CHANGE;
        const unsigned layout = word(m, EXTRA_VIEW) ? views : views - 1;
        const uint32_t defaults = word(m, PROFILE_TYPE) ? 0x8df364 : 0x8df524;
        const unsigned preset = word(m, PROFILES + 2u * layout);
        value = word(m, defaults + 0x70u * layout + 0x0eu * preset + offset);
        if (half_horizon) value *= 2;
    } else {
        if (word(m, COOLDOWN) != 5) return XTR_PAUSE_NO_CHANGE;
        value = (int32_t)word(m, setting) + (option == 0x9120e2 || option == 0x9121ac ? -1 : 1);
        if (value < 10 || (height ? value > 90 : value >= (int32_t)word(m, VIEW_HEIGHT) - 2))
            return XTR_PAUSE_NO_CHANGE;
    }
    set_word(m, setting, (uint16_t)value);
    set_word(m, longword(m, PROFILE) + offset, (uint16_t)(half_horizon ? value / 2 : value));
    return XTR_PAUSE_REPROJECT;
}

static void cycle_dust(XtrEffectMemory m)
{
    const int32_t old = signed_word(word(m, DUST_MODE));
    const int32_t mode = old > 0 ? -1 : old + 1;
    set_word(m, DUST_MODE, (uint16_t)mode);
    if (mode < 0) memset(at(m, DUST, XTR_DUST_CARS * XTR_DUST_BANK_BYTES), 0xff, XTR_DUST_CARS * XTR_DUST_BANK_BYTES);
    const unsigned first = word(m, LINK_OFFSET) ? word(m, FIRST_DRIVER) : 0;
    const unsigned players = word(m, VIEWS);
    for (unsigned i = 0; i < XTR_DUST_CARS; ++i) {
        const bool visible = mode > 0 || (mode == 0 && i >= first && i < first + players);
        set_long(m, CARS + i * CAR_BYTES + DUST_POINTER, visible ? DUST + i * XTR_DUST_BANK_BYTES : 0);
    }
}

XtrPauseAction xtr_change_pause_option(XtrEffectMemory m, uint32_t option)
{
    switch (option) {
    case 0x9120e2: case 0x912118: case 0x91214e: case 0x9121ac: case 0x9121ec: case 0x912232:
        return adjust_projection(m, option);
    }
    if (!word(m, KEY_EDGE)) return XTR_PAUSE_NO_CHANGE;
    switch (option) {
    case XTR_PAUSE_PREVIOUS:
    case XTR_PAUSE_NEXT: {
        const unsigned current = word(m, XTR_PAUSE_PAGE);
        const unsigned step = option == XTR_PAUSE_PREVIOUS ? MENU_PAGES - 1 : 1;
        select_page(m, (current + step) % MENU_PAGES);
        break;
    }
    case 0x911e86: {
        const uint16_t mode = (uint16_t)(0u - word(m, PANORAMA));
        const uint16_t last = (uint16_t)(word(m, VIEW_HEIGHT) - 1u);
        set_word(m, PANORAMA, mode);
        set_word(m, longword(m, PROFILE) + 6, mode);
        xtr_display_reset_dirty_rows(m, last);
        break;
    }
    case 0x911ed4: case 0x911f02: case 0x911f2e: {
        const int before = word(m, FRAME_CAP);
        const int stepped = before + (option == 0x911ed4 ? 1 : -1);
        const uint16_t mode = (uint16_t)(option == 0x911f2e || stepped < 1 ? 1 : stepped > 5 ? 5 : stepped);
        set_word(m, FRAME_CAP, mode);
        set_word(m, longword(m, PROFILE) + 12, mode);
        break;
    }
    case XTR_PAUSE_LAP_ACTION:
        if (option_available(m, option)) {
            const int32_t mode = signed_word(word(m, XTR_PAUSE_LAP_TIMES));
            set_word(m, XTR_PAUSE_LAP_TIMES, (uint16_t)(mode <= -1 ? 1 : mode - 1));
        }
        break;
    case 0x9124de:
        cycle_dust(m);
        break;
    }
    return XTR_PAUSE_NO_CHANGE;
}
