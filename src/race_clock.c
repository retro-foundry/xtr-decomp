#include "race_clock.h"

/* Original PAL field count, publication counter and raw key debounce. */
void xtr_race_clock_tick(XtrRaceClock *clock)
{
    ++clock->fields;
    if (++clock->field_in_second == 50) {
        clock->field_in_second = 0;
        clock->frames_last_second = clock->frames_this_second;
        clock->frames_this_second = 0;
    }
    if (!(clock->input_cooldown & 0x8000u))
        --clock->input_cooldown;
}

/* The order of the two fades matters. At -1 the light positions retreat
 * and free the countdown artwork, then at -2 the restored HUD moves in. */
XtrCountdownUpdate xtr_countdown_tick(XtrCountdown *countdown)
{
    switch (countdown->phase) {
    case 5:
    case 3:
    case 2:
    case 1:
    case 0:
        if (!(--countdown->ticks & 0x8000u))
            break;
        switch (countdown->phase) {
        case 5:
            countdown->phase = 4;
            return (XtrCountdownUpdate){XTR_COUNTDOWN_INSTALL_LIGHTS, 0, 0};
        case 0:
            countdown->phase = -1;
            return (XtrCountdownUpdate){XTR_COUNTDOWN_HIDE_GREEN, 0, 0};
        default:
            --countdown->phase;
            countdown->ticks = countdown->phase == 2 ? 75 : countdown->phase == 1 ? 60 : 125;
            return (XtrCountdownUpdate){XTR_COUNTDOWN_SHOW_SIGNAL,
                                        4 - countdown->phase, 27 - countdown->phase};
        }
    case 4:
        countdown->light_y += UINT32_C(0x01010101);
        if (countdown->light_y == UINT32_C(0x40404040)) {
            countdown->phase = 3;
            countdown->ticks = 75;
            return (XtrCountdownUpdate){XTR_COUNTDOWN_SHOW_SIGNAL, 1, 24};
        }
        return (XtrCountdownUpdate){XTR_COUNTDOWN_MOVE_LIGHTS, 0, 0};
    case -1:
        countdown->light_y -= UINT32_C(0x01010101);
        if (countdown->light_y == UINT32_C(0x20202020)) {
            countdown->phase = -2;
            return (XtrCountdownUpdate){XTR_COUNTDOWN_RESTORE_LIGHTS, 0, 0};
        }
        return (XtrCountdownUpdate){XTR_COUNTDOWN_MOVE_LIGHTS, 0, 0};
    case -2:
        countdown->light_y += UINT32_C(0x01010101);
        ++countdown->extra_light_y;
        if (countdown->light_y == UINT32_C(0x40404040)) {
            countdown->phase = -3;
            return (XtrCountdownUpdate){XTR_COUNTDOWN_DONE, 0, 0};
        }
        return (XtrCountdownUpdate){XTR_COUNTDOWN_MOVE_LIGHTS, 0, 0};
    }
    return (XtrCountdownUpdate){XTR_COUNTDOWN_WAIT, 0, 0};
}
