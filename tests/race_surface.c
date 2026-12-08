#include "race_surface.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    CHECK(xtr_surface_tile_offset(40u << 16, 2048u << 16) == 1);
    CHECK(xtr_surface_tile_offset(63u << 16, 2080u << 16) == 513);
    CHECK(xtr_surface_tile_offset(64u << 16, 2016u << 16) == 130562);
    XtrSurfaceSpeed speed = xtr_surface_speed(1024, 900, false);
    CHECK(speed.magnitude == 1024 && speed.scaled_speed == 900 && !speed.set_reverse_deadline);
    speed = xtr_surface_speed((uint16_t)-1024, 900, true);
    CHECK(speed.magnitude == 1024 && speed.scaled_speed == (uint16_t)-894 && !speed.set_reverse_deadline);
    CHECK(xtr_surface_speed(1, 512, false).set_reverse_deadline);
    CHECK(!xtr_surface_speed((uint16_t)-1, 512, false).set_reverse_deadline);

    XtrTravel car = {.heading = 1024, .travel = 0xb4000 - 1024, .tuning = 2000};
    XtrTravelUpdate direction = xtr_surface_travel(&car);
    CHECK(direction.initial_left && direction.angle_step == 2048 && direction.travel == 1024);
    CHECK(direction.direction == 1 && direction.slip == 0);
    car.heading = 500 + 0x5a000;
    car.travel = 500;
    CHECK(xtr_surface_travel(&car).angle_step == 18432);
    car.heading = 500;
    car.travel = 500 + 0x5a000;
    CHECK(xtr_surface_travel(&car).angle_step == 18432);

    car = (XtrTravel){.heading = 0, .travel = 10000, .speed = 1024};
    direction = xtr_surface_travel(&car);
    CHECK(direction.travel == 9676 && direction.slip == 9);
    car.opposing_turn = true;
    direction = xtr_surface_travel(&car);
    CHECK(direction.travel == 7976 && direction.slip == 7);
    car.travel = 10;
    CHECK(xtr_surface_travel(&car).travel == 0);
    car.heading = car.travel;
    CHECK(!xtr_surface_travel(&car).heading_changed);
    return EXIT_SUCCESS;
}
