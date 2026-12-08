#include "race_clock.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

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
    return EXIT_SUCCESS;
}
