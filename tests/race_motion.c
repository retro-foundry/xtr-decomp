#include "race_motion.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    const XtrRacePosition origin = {1000, 2000};
    const XtrRaceDirection travel = {256, (uint16_t)-256}, recoil = {256, 256};
    XtrRaceMotion movement = xtr_race_motion(origin, travel, recoil, 1024, 0);
    CHECK(movement.position.x == 5096 && movement.position.z == 6096);
    CHECK(movement.last_step == 16 && !movement.residual && movement.z_carry);
    movement = xtr_race_motion(origin, travel, recoil, 1024, (uint16_t)-1024);
    CHECK(movement.position.x == 1000 && movement.position.z == 10192);
    CHECK(movement.residual == (uint16_t)-1000 && movement.last_step == (uint16_t)-16);
    movement = xtr_race_motion(origin, travel, recoil, (uint16_t)-1, 1);
    CHECK(movement.position.x == 744 && movement.position.z == 1744 && !movement.residual);
    CHECK(movement.last_step == 0);
    movement = xtr_race_retry_motion(origin, travel, recoil, 0, 1024);
    CHECK(movement.position.x == 5096 && movement.position.z == (uint32_t)(2000 - 4096));
    CHECK(movement.residual == 1024 && movement.last_step == 16);
    const XtrRacePosition axle = xtr_race_rear_point(origin, travel).position;
    CHECK(axle.x == (uint32_t)(1000 - 256 * 664) && axle.z == (uint32_t)(2000 - 256 * 664));
    return EXIT_SUCCESS;
}
