#include "race_loop.h"
#include "race_car_tick.h"
#include "race_effect_tick.h"
#include "race_match_control.h"
#include "race_field.h"

enum {
    READY = 0x8e14ae, ELAPSED = 0x8e14b0, BUSY = 0x8e14a6, CLOCK_FRAMES = 0x8e14aa, CAP = 0x8e14b4,
    SHOWN = 0x8e145c, LATCHED = 0x8e145e, QUEUED = 0x902340, DRAWING = 0x902342,
    DRAW_BUFFER = 0x902344, DRAW_BUFFERS = 0x902230, BUFFER_CHAIN = 0x902224,
    PUBLISH_CALLBACK = 0x8e1444, RACE_DONE = 0x8e1506, SETTINGS = 0x8e1f60, STATUS = 0x60,
    PAUSE_STATE = 0x8e151c, LINK_MODE = 0x8e1414, DEBOUNCE = 0x912c18,
    START_PHASE = 0x90ecc4, GREEN = 0xfffd, NOTICE_TIMER = 0x90fa0a, NOTICE_PLAYER = 0x90fa08,
    INPUT_POLL = 0x8e153c, INPUT_PERIOD = 0x8e153e, DRIVER_INPUTS = 0x912c26,
    EFFECT_COUNTER = 0x8e14c2, EFFECT_CLOCK = 0x8e14c6,
    KEY_ENTRY = 0x911dcc, HUD_ENTRY = 0x91ddf2, LEGACY_DISPLAY_TOKEN = 0xdff000,
};

static uint16_t read16(const XtrRaceLoop *l, uint32_t at) { return l->read16(l->context, at); }
static uint32_t read32(const XtrRaceLoop *l, uint32_t at) { return l->read32(l->context, at); }
static void write16(const XtrRaceLoop *l, uint32_t at, uint16_t v) { l->write16(l->context, at, v); }
static void write32(const XtrRaceLoop *l, uint32_t at, uint32_t v) { l->write32(l->context, at, v); }
static void phase(const XtrRaceLoop *l, uint32_t entry, uint32_t end) { l->phase(l->context, entry, end); }
static void stage(const XtrRaceLoop *l, XtrRaceFieldStage what) { l->stage(l->context, what); }
static void lo_word(uint32_t *slot, uint16_t word) { *slot = (*slot & 0xffff0000u) | word; }
static void logic(XtrCallbackState *f, unsigned bits, uint32_t value)
{
    xtr_callback_keep_x(f, xtr_word_test(value, bits).flags);
}
static void compare_word(XtrCallbackState *f, uint16_t a, uint16_t b)
{
    xtr_callback_keep_x(f, xtr_word_sum(a, b, 16, true).flags);
}

void xtr_race_begin_render(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    const uint16_t ready = read16(l, READY);
    lo_word(&f->d[0], ready);
    logic(f, 16, ready);
    if (!ready) return;

    write16(l, READY, 0);
    logic(f, 16, 0);
    phase(l, KEY_ENTRY, 0x91cc42);
    phase(l, 0x91cfae, 0x91cc46); /* Snapshot updated camera and cars. */
    phase(l, 0x90fd08, 0x91cc4c); /* Draw the indexed frame. */
    f->a[0] = read32(l, PUBLISH_CALLBACK);
    l->push_continuation(l->context, XTR_RACE_RENDER_RESUME);
    f->pc = f->a[0];
}

void xtr_race_resume_render(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    const uint16_t done = read16(l, RACE_DONE);
    if (xtr_race_after_publication(done != 0) == XTR_FIELD_WAIT) {
        logic(f, 16, done);
        f->pc = XTR_RACE_RENDER_WAIT;
        return;
    }
    lo_word(&f->d[1], 0);
    f->a[0] = read32(l, SETTINGS);
    const uint16_t status = read16(l, f->a[0] + STATUS);
    compare_word(f, status, 2);
    if (status == 2) {
        write16(l, f->a[0] + STATUS, 0);
        logic(f, 16, 0);
    }
    f->pc = l->pop_continuation(l->context, true);
}

bool xtr_race_finish_publication(const XtrRaceLoop *l)
{
    const uint16_t queued = read16(l, QUEUED), drawing = read16(l, DRAWING);
    XtrRaceRing ring;
    if (!xtr_race_publish_buffers(queued, drawing, &ring)) return false;
    write16(l, SHOWN, ring.shown);
    write16(l, BUSY, 0);
    write16(l, DRAWING, ring.drawing);
    write32(l, DRAW_BUFFER, read32(l, DRAW_BUFFERS + 4u * ring.drawing));
    write16(l, QUEUED, ring.queued);
    l->frame->a[6] = LEGACY_DISPLAY_TOKEN;
    l->frame->pc = l->pop_continuation(l->context, false);
    return true;
}

static void tick_cadence(const XtrRaceLoop *l, bool playing)
{
    XtrCallbackState *const f = l->frame;
    XtrRaceCadence cadence = {
        read16(l, ELAPSED), read16(l, READY), read16(l, BUSY),
        read16(l, CLOCK_FRAMES), read16(l, SHOWN), read16(l, LATCHED),
    };
    const uint16_t cap = read16(l, CAP);
    const XtrRaceCadence before = cadence;
    const XtrCadenceAction action = xtr_race_cadence_tick(&cadence, cap, playing);
    write16(l, ELAPSED, cadence.elapsed);
    if (action == XTR_CADENCE_WAIT_CAP) {
        lo_word(&f->d[0], cadence.elapsed);
        f->x = before.elapsed == UINT16_MAX;
        compare_word(f, cadence.elapsed, cap);
        return;
    }
    write16(l, READY, cadence.ready);
    if (action == XTR_CADENCE_WAIT_DISPLAY) {
        lo_word(&f->d[0], cadence.busy);
        f->x = before.ready == UINT16_MAX;
        logic(f, 16, cadence.busy);
        return;
    }
    write16(l, LATCHED, cadence.latched);
    write16(l, BUSY, cadence.busy);
    if (playing) write16(l, CLOCK_FRAMES, cadence.frames);
    lo_word(&f->d[0], cadence.shown);
    const uint32_t index = (uint32_t)(int32_t)(int16_t)cadence.shown;
    f->d[1] = read32(l, BUFFER_CHAIN + 4u * index);
    f->x = (playing ? before.frames : before.ready) == UINT16_MAX;
    logic(f, 16, 0);
}

static void tick_notice(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    uint16_t timer = read16(l, NOTICE_TIMER);
    logic(f, 16, timer);
    if (!timer) return;
    const XtrRaceNotice action = xtr_race_notice_tick(&timer);
    write16(l, NOTICE_TIMER, timer);
    f->x = false;
    lo_word(&f->d[4], 6);
    lo_word(&f->d[5], 9);
    lo_word(&f->d[6], 1);
    lo_word(&f->d[7], read16(l, NOTICE_PLAYER));
    const uint16_t cursor = timer & 15u;
    lo_word(&f->d[0], cursor);
    if (cursor) compare_word(f, cursor, 8);
    else logic(f, 16, 0);
    if (action == XTR_NOTICE_SHOW) phase(l, 0x91ca64, 0x91d1aa);
    if (action == XTR_NOTICE_HIDE) phase(l, 0x91cad0, 0x91d1b0);
}

static void poll_controls(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    uint16_t remaining = read16(l, INPUT_POLL);
    xtr_callback_arithmetic(f, xtr_word_sum(remaining, 1, 16, true).flags);
    const bool sample = xtr_race_control_poll(&remaining, read16(l, INPUT_PERIOD));
    write16(l, INPUT_POLL, remaining);
    if (!sample) return;
    logic(f, 16, remaining);
    f->a[6] = LEGACY_DISPLAY_TOKEN;
    phase(l, XTR_MATCH_READ_CONTROLLERS, 0x91d22e);
    const uint16_t linked = read16(l, LINK_MODE);
    logic(f, 16, linked);
    if (linked) {
        f->a[6] = LEGACY_DISPLAY_TOKEN;
        phase(l, 0x91bd68, 0x91d240);
    }
}

static void increment_effect_word(const XtrRaceLoop *l, uint32_t at)
{
    const XtrWordResult word = xtr_word_sum(read32(l, at), 1, 32, false);
    xtr_callback_arithmetic(l->frame, word.flags);
    write32(l, at, word.value);
}

static void play_field(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    f->d[1] = 1;
    tick_cadence(l, true);
    const uint16_t start = read16(l, START_PHASE);
    lo_word(&f->d[0], start);
    compare_word(f, start, GREEN);
    if (start != GREEN) phase(l, XTR_MATCH_COUNTDOWN, 0x91d16c);
    stage(l, XTR_RACE_FIELD_PALETTE);
    phase(l, HUD_ENTRY, 0x91d174);
    tick_notice(l);

    lo_word(&f->d[0], 3);
    logic(f, 16, 3);
    phase(l, 0x91cd50, 0x91d1b8); /* Race random word for the effect tick. */
    const uint16_t draw = (uint16_t)f->d[0];
    if (!draw) increment_effect_word(l, EFFECT_COUNTER);
    if ((int16_t)draw < 3) increment_effect_word(l, EFFECT_CLOCK);
    stage(l, XTR_RACE_FIELD_EFFECT_SLOT);
    stage(l, XTR_RACE_FIELD_COURSE_OBJECTS);
    stage(l, XTR_RACE_FIELD_TRANSIENTS);
    phase(l, XTR_EFFECT_PROJECTILE_FIELD, 0x91d210);
    poll_controls(l);
    f->d[6] = read32(l, DRIVER_INPUTS);
    logic(f, 32, f->d[6]);
    phase(l, 0x913548, 0x91d24c);

    const uint16_t phase_after_updates = read16(l, START_PHASE);
    logic(f, 16, phase_after_updates);
    if ((int16_t)phase_after_updates > 0) phase(l, XTR_MATCH_SAMPLE_GRID, 0x91d258);
    else phase(l, XTR_CAR_FIELD_BEGIN, 0x91d260); /* Cars and computer drivers. */
    stage(l, XTR_RACE_FIELD_RESULTS);
    f->a[6] = LEGACY_DISPLAY_TOKEN;
    phase(l, 0x91fdb6, 0x91d434);
    phase(l, XTR_MATCH_CLOCK, 0x91d438);
}

static void pause_field(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    const uint16_t debounce = read16(l, DEBOUNCE);
    logic(f, 16, debounce);
    if (debounce) {
        const XtrWordResult tick = xtr_word_sum(debounce, 1, 16, true);
        xtr_callback_arithmetic(f, tick.flags);
        write16(l, DEBOUNCE, (uint16_t)tick.value);
    }
    f->d[1] = 0;
    tick_cadence(l, false);
    const uint16_t linked = read16(l, LINK_MODE);
    logic(f, 16, linked);
    if (linked) {
        f->a[6] = LEGACY_DISPLAY_TOKEN;
        phase(l, 0x91be8e, 0x91d476);
    }
    phase(l, 0x91fdb6, 0x91d47c); /* Keep audio live without advancing the race clock. */
}

void xtr_race_update_field(const XtrRaceLoop *l)
{
    XtrCallbackState *const f = l->frame;
    const uint16_t paused = read16(l, PAUSE_STATE);
    for (int i = 5; i >= 0; --i) l->push_continuation(l->context, f->a[i]);
    for (int i = 7; i >= 1; --i) l->push_continuation(l->context, f->d[i]);
    lo_word(&f->d[0], paused);
    compare_word(f, paused, 1);
    if (paused == 1) pause_field(l);
    else play_field(l);
    for (unsigned i = 1; i < 8; ++i) f->d[i] = l->pop_continuation(l->context, true);
    for (unsigned i = 0; i < 6; ++i) f->a[i] = l->pop_continuation(l->context, true);
}

XtrRaceLoopResult xtr_race_advance(const XtrRaceLoop *l, uint8_t controls, bool *awaiting_release)
{
    XtrCallbackState *const f = l->frame;
    if (f->pc == XTR_RACE_FRAME_PUBLISHED && !xtr_race_finish_publication(l))
        return XTR_RACE_LOOP_BROKEN_RING;
    const bool fire = (controls & 16u) != 0;
    if (!fire) *awaiting_release = false;
    l->input(l->context, controls, fire && !*awaiting_release);

    const XtrCallbackState foreground = *f;
    f->pc = 0x91d144;
    f->a[6] = LEGACY_DISPLAY_TOKEN;
    xtr_race_update_field(l);
    *f = foreground;
    for (unsigned limit = 1000000; f->pc != XTR_RACE_FRAME_PUBLISHED; --limit) {
        if (l->returned_to_menu(l->context)) return XTR_RACE_LOOP_MENU;
        if (f->pc == XTR_RACE_RENDER_WAIT && !read16(l, READY)) return XTR_RACE_LOOP_WAIT;
        if (!limit) return XTR_RACE_LOOP_NO_BOUNDARY;
        l->step(l->context);
    }
    return XTR_RACE_LOOP_FRAME;
}
