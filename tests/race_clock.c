#include "race_clock.h"
#include "race_match_control.h"
#include "race_ram.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

enum { RAM = 0x8e0000, STACK = 0x8e3000, CONTINUATION = 0x91d16c };
typedef struct {
    XtrCallbackState frame;
    uint32_t called[2];
    unsigned calls;
    uint8_t data[0x40000];
} MatchFixture;
static MatchFixture fixture;

static uint8_t *match_span(void *context, uint32_t address, uint32_t bytes)
{
    MatchFixture *f = context;
    const uint32_t offset = address - RAM;
    if (offset >= sizeof f->data || bytes > sizeof f->data - offset) abort();
    return f->data + offset;
}

static void match_call(void *context, uint32_t entry)
{
    MatchFixture *f = context;
    if (f->calls >= sizeof f->called / sizeof *f->called) abort();
    f->called[f->calls++] = entry;
    if (entry == XTR_MATCH_SHOW_SIGNAL) f->frame.d[0] *= 1024; /* Same scratch change as a live paint. */
}

int main(void)
{
    XtrRaceClock clock = {UINT32_MAX, 48, 23, 18, 0};
    xtr_race_clock_tick(&clock);
    CHECK(clock.fields == 0 && clock.field_in_second == 49 && clock.input_cooldown == UINT16_MAX);
    CHECK(clock.frames_this_second == 23 && clock.frames_last_second == 18);
    xtr_race_clock_tick(&clock);
    CHECK(clock.fields == 1 && clock.field_in_second == 0 && clock.input_cooldown == UINT16_MAX);
    CHECK(clock.frames_this_second == 0 && clock.frames_last_second == 23);

    XtrCountdown countdown = {5, 1, 0x20202020u, 0xff};
    CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_WAIT);
    CHECK(countdown.phase == 5 && countdown.ticks == 0);
    CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_INSTALL_LIGHTS);
    for (unsigned i = 0; i < 31; ++i)
        CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_MOVE_LIGHTS);
    const uint16_t durations[] = {75, 75, 60, 125};
    for (unsigned i = 0; i < 4; ++i) {
        const XtrCountdownUpdate update = xtr_countdown_tick(&countdown);
        CHECK(update.action == XTR_COUNTDOWN_SHOW_SIGNAL && update.signal == i + 1 && update.cue == i + 24);
        CHECK(countdown.phase == 3 - (int)i && countdown.ticks == durations[i]);
        for (unsigned j = 0; j < durations[i]; ++j)
            CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_WAIT);
    }
    CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_HIDE_GREEN);
    CHECK(countdown.phase == -1 && countdown.light_y == 0x40404040u);
    for (unsigned i = 0; i < 31; ++i)
        CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_MOVE_LIGHTS);
    CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_RESTORE_LIGHTS);
    CHECK(countdown.phase == -2 && countdown.light_y == 0x20202020u && countdown.extra_light_y == 0xff);
    for (unsigned i = 0; i < 31; ++i)
        CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_MOVE_LIGHTS);
    CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_DONE);
    CHECK(countdown.phase == -3 && countdown.light_y == 0x40404040u && countdown.extra_light_y == 31);
    CHECK(xtr_countdown_tick(&countdown).action == XTR_COUNTDOWN_WAIT);

    const XtrEffectMemory memory = {.context = &fixture, .memory = match_span};
    XtrCallbackState *f = &fixture.frame;
    f->a[7] = STACK;
    xtr_ram_write32(memory, STACK, CONTINUATION);
    xtr_ram_write32(memory, 0x8e14ca, UINT32_MAX);
    xtr_ram_write16(memory, 0x8e14ac, 49);
    xtr_ram_write16(memory, 0x8e14aa, 23);
    xtr_match_tick_clock(f, memory);
    CHECK(f->pc == CONTINUATION && f->a[7] == STACK + 4);
    CHECK(xtr_ram_read32(memory, 0x8e14ca) == 0 && xtr_ram_read16(memory, 0x8e14ac) == 0);
    CHECK(xtr_ram_read16(memory, 0x8e14aa) == 0 && xtr_ram_read16(memory, 0x8e14a8) == 23);
    CHECK(xtr_ram_read16(memory, 0x912c14) == UINT16_MAX && f->x && f->n && f->c);

    f->a[7] = STACK;
    f->d[0] = 1;
    xtr_ram_write16(memory, 0x8e1410, 1);
    CHECK(xtr_match_tick_countdown(f, memory, match_call));
    CHECK(fixture.calls == 2 && fixture.called[0] == XTR_MATCH_SHOW_SIGNAL && fixture.called[1] == 0x91fcfa);
    CHECK(f->pc == XTR_MATCH_START_CUE && f->d[0] == (4096 | 27) && f->a[7] == STACK);
    CHECK(xtr_ram_read16(memory, 0x90ecc4) == 0 && xtr_ram_read16(memory, 0x90ecc6) == 125);

    fixture.calls = 0;
    f->d[0] = 0xfffe;
    xtr_ram_write32(memory, 0x91b722, 0x3f3f3f3f);
    xtr_ram_write8(memory, 0x91b726, UINT8_MAX);
    CHECK(xtr_match_tick_countdown(f, memory, match_call));
    CHECK(fixture.calls == 1 && fixture.called[0] == 0x91b634 && f->pc == CONTINUATION && f->a[7] == STACK + 4);
    CHECK(xtr_ram_read32(memory, 0x91b722) == 0x40404040 && xtr_ram_read8(memory, 0x91b726) == 0);
    CHECK(xtr_ram_read16(memory, 0x90ecc4) == 0xfffd);
    return EXIT_SUCCESS;
}
