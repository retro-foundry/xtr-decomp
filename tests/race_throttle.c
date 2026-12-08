#include "race_throttle.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    XtrThrottle car = {.speed = 1024, .human = true, .boosting = true, .ai_shift = 2};
    CHECK(xtr_throttle_curve_index(&car, true) == 4);
    CHECK(xtr_throttle_tick(&car, true, false, 64, false).d0 == 32 && car.speed == 1120);
    car.speed = 1024;
    car.human = false;
    CHECK(xtr_throttle_tick(&car, true, false, 64, false).ai_derate && car.speed == 1096);
    car.speed = 1024;
    CHECK(xtr_throttle_tick(&car, true, true, 64, false).ai_derate && car.speed == 1112);
    car.speed = 1024;
    car.boosting = false;
    CHECK(!xtr_throttle_tick(&car, true, true, 64, false).ai_derate && car.speed == 1088);

    car = (XtrThrottle){.speed = 100, .field = 1200, .braking_step = 150, .human = true};
    CHECK(xtr_throttle_curve_index(&car, false) < 0);
    CHECK(xtr_throttle_tick(&car, false, false, 0, false).d0_is_deadline);
    CHECK(!car.speed && car.reverse_after == 1209);
    car.field = 1209;
    CHECK(xtr_throttle_curve_index(&car, false) < 0);
    CHECK(!xtr_throttle_tick(&car, false, false, 0, false).d0 && !car.speed);
    ++car.field;
    CHECK(xtr_throttle_curve_index(&car, false) == 0);
    xtr_throttle_tick(&car, false, true, 64, false);
    CHECK(car.speed == (uint16_t)-64);
    CHECK(xtr_throttle_curve_index(&car, true) < 0);
    xtr_throttle_tick(&car, true, false, 0, false);
    CHECK(car.speed == 86 && car.reverse_after == UINT32_C(0x7fff0000));

    car.reverse_after = UINT32_MAX; /* Signed deadline -1 has passed at zero. */
    car.field = 0;
    car.speed = 0;
    CHECK(xtr_throttle_curve_index(&car, false) == 0);
    return EXIT_SUCCESS;
}
