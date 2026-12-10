#include "race_match_control.h"
#include "control_editor.h"
#include "race_clock.h"
#include "race_ram.h"
#include "race_start_signal.h"

enum {
    LIGHT_Y = 0x91b722, LIGHT_EXTRA_Y = 0x91b726, PHASE_ACTIONS = 0x91c738,
    START_PHASE = 0x90ecc4, START_TIMER = 0x90ecc6, PLAY_START_MUSIC = 0x8e1410,
    REQUEST_REDRAW = 0x8e1476, SECOND_FIELD = 0x8e14ac, FIELDS = 0x8e14ca,
    FRAME_RATE_NOW = 0x8e14aa, FRAME_RATE_LAST = 0x8e14a8, INPUT_COOLDOWN = 0x912c14,
    MOVE_EDGE_MARKERS = 0x91b634, CHANGE_MUSIC = 0x91fcfa, LEGACY_DISPLAY = 0xdff000,
};

static void low_word(uint32_t *d, uint16_t v) { *d = (*d & 0xffff0000u) | v; }
static void low_byte(uint32_t *d, uint8_t v) { *d = (*d & 0xffffff00u) | v; }
static void logic(XtrCallbackState *f, unsigned width, uint32_t value)
{
    xtr_callback_keep_x(f, xtr_word_test(value, width).flags);
}
static void compare(XtrCallbackState *f, unsigned width, uint32_t left, uint32_t right)
{
    xtr_callback_keep_x(f, xtr_word_sum(left, right, width, true).flags);
}
static void arithmetic(XtrCallbackState *f, unsigned width, uint32_t left, uint32_t right, bool sub)
{
    xtr_callback_arithmetic(f, xtr_word_sum(left, right, width, sub).flags);
}
static void resume_caller(XtrCallbackState *f, XtrEffectMemory m)
{
    f->pc = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
}

void xtr_match_tick_clock(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrRaceClock clock = {
        xtr_ram_read32(m, FIELDS), xtr_ram_read16(m, SECOND_FIELD), xtr_ram_read16(m, FRAME_RATE_NOW),
        xtr_ram_read16(m, FRAME_RATE_LAST), xtr_ram_read16(m, INPUT_COOLDOWN),
    };
    const uint16_t old_field = clock.field_in_second, old_cooldown = clock.input_cooldown;
    xtr_race_clock_tick(&clock);
    xtr_ram_write32(m, FIELDS, clock.fields);
    xtr_ram_write16(m, SECOND_FIELD, clock.field_in_second);
    if (old_field == 49) {
        xtr_ram_write16(m, FRAME_RATE_LAST, clock.frames_last_second);
        xtr_ram_write16(m, FRAME_RATE_NOW, clock.frames_this_second);
    }
    arithmetic(f, 16, old_field, 1, false);
    logic(f, 16, old_cooldown);
    if (!f->n) {
        xtr_ram_write16(m, INPUT_COOLDOWN, clock.input_cooldown);
        arithmetic(f, 16, old_cooldown, 1, true);
    }
    resume_caller(f, m);
}

bool xtr_match_tick_countdown(XtrCallbackState *f, XtrEffectMemory m, void (*call)(void *, uint32_t))
{
    const uint16_t phase_word = (uint16_t)f->d[0];
    const int phase = (phase_word & 0x8000u) ? (int)phase_word - 0x10000 : phase_word;
    if (phase < -2 || phase > 5) return false;
    const uint16_t old_ticks = xtr_ram_read16(m, START_TIMER);
    const uint32_t old_y = xtr_ram_read32(m, LIGHT_Y);
    const uint8_t old_extra = xtr_ram_read8(m, LIGHT_EXTRA_Y);
    XtrCountdown countdown = {(int16_t)phase, old_ticks, old_y, old_extra};
    const XtrCountdownUpdate update = xtr_countdown_tick(&countdown);

    f->a[0] = xtr_ram_read32(m, PHASE_ACTIONS + 4u * xtr_ram_word_index(phase_word));
    if (phase == 4 || phase < 0) {
        arithmetic(f, 32, old_y, UINT32_C(0x01010101), phase == -1);
        xtr_ram_write32(m, LIGHT_Y, countdown.light_y);
        if (phase == -2) {
            arithmetic(f, 8, old_extra, 1, false);
            xtr_ram_write8(m, LIGHT_EXTRA_Y, countdown.extra_light_y);
        }
        call(m.context, MOVE_EDGE_MARKERS);
        compare(f, 32, countdown.light_y, phase == -1 ? UINT32_C(0x20202020) : UINT32_C(0x40404040));
    } else {
        arithmetic(f, 16, old_ticks, 1, true);
        xtr_ram_write16(m, START_TIMER, (uint16_t)(old_ticks - 1u));
    }
    if (countdown.phase != phase) {
        const uint16_t next = (uint16_t)countdown.phase;
        xtr_ram_write16(m, START_PHASE, next);
        logic(f, 16, next);
    }
    switch (update.action) {
    case XTR_COUNTDOWN_INSTALL_LIGHTS: f->pc = XTR_MATCH_INSTALL_LIGHTS; break;
    case XTR_COUNTDOWN_RESTORE_LIGHTS: f->pc = XTR_MATCH_RESTORE_LIGHTS; break;
    case XTR_COUNTDOWN_SHOW_SIGNAL:
        xtr_ram_write16(m, START_TIMER, countdown.ticks);
        f->d[0] = update.signal;
        logic(f, 32, update.signal);
        call(m.context, XTR_MATCH_SHOW_SIGNAL);
        if (countdown.phase == 0) {
            logic(f, 16, xtr_ram_read16(m, PLAY_START_MUSIC));
            if (!f->z) call(m.context, CHANGE_MUSIC);
        }
        low_byte(&f->d[0], update.cue);
        logic(f, 8, update.cue);
        f->pc = XTR_MATCH_START_CUE;
        break;
    default: resume_caller(f, m); break;
    }
    return true;
}

static bool sample_grid(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrLaunchGrid grid;
    if (!xtr_sample_launch_grid(m, &grid)) return false;
    f->a[4] = grid.car;
    low_word(&f->d[7], grid.remaining);
    if (grid.sampled_human) low_byte(&f->d[6], grid.controls);
    f->x = 0;
    if (grid.stopped_at_computer) {
        logic(f, 16, 0);
    } else {
        switch (grid.edge) {
        case XTR_LAUNCH_RELEASED: logic(f, 16, 0); break;
        case XTR_LAUNCH_HELD: logic(f, 16, grid.latch); break;
        case XTR_LAUNCH_OUTSIDE_COUNTDOWN: compare(f, 16, grid.phase, 1); break;
        case XTR_LAUNCH_TOO_EARLY: compare(f, 16, grid.ticks, 6); break;
        case XTR_LAUNCH_BOOST: logic(f, 16, 220); break;
        }
    }
    return true;
}

bool xtr_match_start_signal(XtrCallbackState *f, XtrEffectMemory m)
{
    if (f->pc == XTR_MATCH_SAMPLE_GRID) return sample_grid(f, m);
    if (f->pc == XTR_MATCH_START_CUE) {
        const uint8_t cue = (uint8_t)f->d[0];
        f->a[0] = xtr_broadcast_start_cue(m, cue);
        f->d[7] |= 0xffffu;
        logic(f, 8, cue);
        return true;
    }

    const bool install = f->pc == XTR_MATCH_INSTALL_LIGHTS, restore = f->pc == XTR_MATCH_RESTORE_LIGHTS;
    const bool clear = restore || f->pc == XTR_MATCH_CLEAR_SIGNAL;
    if (!install && !clear && f->pc != XTR_MATCH_SHOW_SIGNAL) return false;
    if (install) {
        xtr_swap_signal_palette(m, false);
        f->a[6] = LEGACY_DISPLAY;
    } else if (restore) {
        xtr_ram_write16(m, REQUEST_REDRAW, 1);
    }
    const uint16_t signal = install ? 0 : (uint16_t)f->d[0];
    XtrSignalStrips strips;
    if (!xtr_draw_signal_strips(m, signal, clear, &strips)) return false;
    if (!clear) {
        f->a[0] = strips.art + 1024;
        f->a[3] = strips.art;
        f->d[0] = signal * 1024u;
    }
    f->a[1] = strips.first - strips.stride + 512u;
    f->a[2] = strips.second - strips.stride + 512u;
    f->a[4] = strips.first;
    f->a[5] = strips.second;
    low_word(&f->d[1], strips.offset);
    f->d[2] = strips.stride;
    f->d[6] |= 0xffffu;
    f->d[7] |= 0xffffu;
    f->x = 0;
    logic(f, 32, strips.last_pixels);
    if (restore) {
        const XtrSignalPalette palette = xtr_swap_signal_palette(m, true);
        f->a[0] = palette.first;
        f->a[1] = palette.second;
        f->a[2] = palette.display_first;
        f->a[3] = palette.display_second;
        f->a[5] = palette.saved;
        low_word(&f->d[0], palette.last_color);
        logic(f, 16, palette.last_color);
    }
    return true;
}

void xtr_match_read_inputs(XtrCallbackState *f, XtrEffectMemory m, const XtrControlSignals *signals)
{
    const XtrControlSample sample = xtr_sample_race_controls(m, signals);
    f->a[0] = 0x912e14;
    f->a[1] = 0x8dd8dc;
    f->d[0] = sample.axis;
    f->d[1] = sample.axis_lines;
    f->d[2] = sample.axis_down;
    f->d[3] = sample.axis_up;
    f->d[6] = sample.packed;
    f->d[7] |= 0xffffu;
    f->x = 0;
    logic(f, 32, sample.packed);
    resume_caller(f, m);
}

void xtr_match_read_ports(XtrCallbackState *f, XtrEffectMemory m, const uint16_t ports[4], bool hold_fire)
{
    XtrControlSignals signals = {.pot_lines = UINT16_MAX, .parallel_lines = UINT8_MAX};
    static const unsigned pad_bits[] = {7, 5, 4, 3, 2};
    for (unsigned socket = 0; socket < 2; ++socket) {
        const uint16_t port = ports[socket];
        signals.joystick[socket] = xtr_control_joystick_word(port);
        /* For the default 1 BUTTON profile, accept every modern face
           button as its single Fire. The other profiles retain raw lanes. */
        const bool fire = (port & XTR_PAD_FIRE) ||
            ((port & XTR_PAD_EXTRA_FACE_BUTTONS) && (xtr_ram_read16(m, XTR_RACE_DEVICE_MODES + socket * 2u) & 0x8000u));
        signals.fire[socket] = fire && (socket != 1 || !hold_fire);
        if (port & 32u) signals.pot_lines ^= socket ? 0x4000u : 0x0400u;
        for (unsigned p = 0; p < sizeof pad_bits / sizeof *pad_bits; ++p)
            if (port & (32u << p)) signals.serial_pad[socket] |= (uint8_t)(1u << pad_bits[p]);
        const uint16_t adapter = ports[2 + socket];
        signals.parallel_lines ^= (uint8_t)((adapter & 15u) << (socket * 4));
        signals.parallel_fire[socket] = (adapter & (XTR_PAD_FIRE | XTR_PAD_EXTRA_FACE_BUTTONS)) != 0;
        signals.parallel_shoulders[socket] = (uint8_t)((adapter & XTR_PAD_SHOULDERS) / XTR_PAD_LEFT_SHOULDER);
    }
    xtr_match_read_inputs(f, m, &signals);
}
