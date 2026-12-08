#include "race_ground.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    XtrGroundCar car = {.speed = 900, .cue = 2, .motion_hint = 2};
    CHECK(xtr_ground_effect(&car, 0, 0) == XTR_GROUND_MOVING && car.speed == 900);
    CHECK(xtr_ground_effect(&car, 3, 0) == XTR_GROUND_UNLIFTED && car.cue == 2);
    CHECK(xtr_ground_effect(&car, 15, 0) == XTR_GROUND_UNLIFTED);
    CHECK(xtr_ground_effect(&car, 1, 0) == XTR_GROUND_MOVING && car.speed == 5120 && car.cue == 17);
    car.speed = (uint16_t)-900;
    xtr_ground_effect(&car, 1, 0);
    CHECK(car.speed == (uint16_t)-5120);
    car.inherited_surface = 1;
    car.speed = 1000;
    xtr_ground_effect(&car, 1, 0);
    CHECK(car.speed == 1000);

    xtr_ground_effect(&car, 2, 0);
    CHECK(car.mode == 12 && !car.height && car.vertical_state == (600u << 16));
    xtr_ground_effect(&car, 12, 0);
    CHECK(car.vertical_state == (660u << 16));
    xtr_ground_effect(&car, 4, 0);
    CHECK(car.mode == 12 && car.height == 256 && car.vertical_state == 0x5ffffu);
    car.speed = 5000;
    xtr_ground_effect(&car, 4, 0);
    CHECK(car.vertical_state == ((300u << 16) | 0xffffu));
    car.mode = 11;
    car.vertical_state = 0;
    xtr_ground_effect(&car, 4, 0);
    CHECK(car.mode == 11 && !car.vertical_state);

    car.mode = 0;
    xtr_ground_effect(&car, 5, 1);
    CHECK(car.motion_hint == 2);
    xtr_ground_effect(&car, 5, 4);
    CHECK(car.motion_hint == 0);
    xtr_ground_effect(&car, 7, 4);
    CHECK(car.motion_hint == 2);
    xtr_ground_effect(&car, 6, 0);
    CHECK(car.motion_hint == 0);
    xtr_ground_effect(&car, 8, 4);
    CHECK(car.motion_hint == UINT16_MAX && car.cue == 21);
    xtr_ground_effect(&car, 8, 0);
    CHECK(car.motion_hint == 0xfffeu);
    car.mode = 12;
    xtr_ground_effect(&car, 8, 4);
    CHECK(car.motion_hint == 0xfffeu);

    car.steering = 1;
    car.travel = 16;
    xtr_ground_effect(&car, 11, 0);
    CHECK(car.travel == 0xb4000u - 48u);
    CHECK(xtr_ground_effect(&car, 9, 0) == XTR_GROUND_STOPPED);
    CHECK(car.mode == 23 && !car.speed && !car.residual && !car.slip && car.cue == 29 && car.sound_stop == 1);
    CHECK(xtr_ground_effect(&car, 10, 0) == XTR_GROUND_STOPPED);
    CHECK(car.mode == 22 && car.vertical_state == 0x9099e2u && car.animation_tag == (uint16_t)-3);
    CHECK(xtr_ground_effect(&car, 13, 0) == XTR_GROUND_STOPPED);
    CHECK(car.vertical_state == 0x908bc2u && car.animation_tag == (uint16_t)-2);
    CHECK(xtr_ground_effect(&car, 14, 0) == XTR_GROUND_STOPPED);
    CHECK(car.vertical_state == 0x9092d2u && car.animation_tag == (uint16_t)-13);
    return EXIT_SUCCESS;
}
