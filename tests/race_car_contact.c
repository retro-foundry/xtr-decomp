#include "race_car_contact.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)
#define POS(x, z) ((XtrRacePosition){(uint32_t)(x) << 17, (uint32_t)(z) << 17})

int main(void)
{
    const XtrRacePosition origin = POS(0, 0);
    XtrCarContact hit = xtr_car_contact(origin, POS(6, 7), 5, 10);
    CHECK(hit.overlap && hit.distance_squared == 85 && hit.z_squared == 49 && hit.radius_squared == 100);
    CHECK(xtr_car_contact(origin, POS(-6, -7), 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, POS(10, 0), 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, POS(0, 10), 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, POS(6, 8), 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, POS(9, 9), 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, POS(0, 0), 0, 0).overlap);
    CHECK(xtr_car_contact(origin, POS(0, 0), 0, 2).overlap);
    CHECK(!xtr_car_contact(origin, POS(0, 0), 0, 1).overlap); /* Width is halved before addition. */
    CHECK(xtr_car_contact((XtrRacePosition){100, 1}, (XtrRacePosition){UINT32_MAX, 1}, 1, 2).overlap);
    CHECK(xtr_car_contact(origin, (XtrRacePosition){(10u << 17) - 1, 0}, 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, (XtrRacePosition){0u - (10u << 17), 0}, 5, 10).overlap);
    CHECK(!xtr_car_contact(origin, POS(16384, 0), 16384, 0).overlap);
    CHECK(xtr_car_contact(origin, POS(16384, 0), 16385, 0).overlap);
    CHECK(!xtr_car_contact(origin, origin, 0x8000u, 0).overlap);
    CHECK(xtr_car_height_contact(20, 15, 20, 18, 0, false).action == XTR_CARS_SAME_LEVEL);
    CHECK(xtr_car_height_contact(20, 15, 19, 18, 0, false).action == XTR_CARS_HOLD_POSITION);
    CHECK(xtr_car_height_contact(20, 15, 19, 0, 0, false).action == XTR_CARS_SELF_HIGHER);
    CHECK(xtr_car_height_contact(20, 10, 30, 18, 0, false).action == XTR_CARS_PASS);
    CHECK(xtr_car_height_contact(20, 40, 30, 18, 0, false).action == XTR_CARS_HOLD_POSITION);
    CHECK(xtr_car_height_contact(20, 40, 30, 0, 0, false).action == XTR_CARS_SAME_LEVEL);
    CHECK(xtr_car_height_contact(20, 15, 30, 18, 0xffff, false).action == XTR_CARS_OTHER_DESCENDING);
    CHECK(xtr_car_height_contact(20, 15, 30, 18, 0, false).action == XTR_CARS_HOLD_POSITION);
    CHECK(xtr_car_height_contact(20, 15, 30, 0, 0, false).action == XTR_CARS_OTHER_RISING);
    const XtrCarHeightContact gone = xtr_car_height_contact(20, 30, 20, 19, 0, true);
    CHECK(gone.action == XTR_CARS_PASS && !gone.changed_difference && gone.extend);

    CHECK(xtr_car_higher_contact((uint16_t)-10, 10, 0).action == XTR_CARS_PASS);
    CHECK(xtr_car_higher_contact((uint16_t)-10, 40, 0).action == XTR_CARS_SAME_LEVEL);
    CHECK(xtr_car_higher_contact((uint16_t)-10, 15, (uint16_t)-500).action == XTR_CARS_OTHER_DESCENDING);
    CHECK(xtr_car_higher_contact((uint16_t)-10, 15, 500).action == XTR_CARS_OTHER_RISING);
    XtrAirImpact air = xtr_car_air_impact(5, (uint16_t)-30, 0, 0, false);
    CHECK(air.response == XTR_AIR_BOUNCE && air.lower_vertical == (uint16_t)-5);
    CHECK(air.upper_vertical == (uint16_t)-25 && air.transferred == 5 && air.extend);
    air = xtr_car_air_impact(10, (uint16_t)-30, 0, 0xfffbu, true);
    CHECK(air.response == XTR_AIR_REFLECT && air.lower_vertical == 10 && air.upper_vertical == 30);
    air = xtr_car_air_impact(10, (uint16_t)-30, 12, 0xfffbu, true);
    CHECK(air.response == XTR_AIR_REFLECT && air.lower_vertical == (uint16_t)-20 && air.transferred == (uint16_t)-30);
    air = xtr_car_air_impact(100, (uint16_t)-30, 12, 0, true);
    CHECK(air.response == XTR_AIR_CRASH_LOWER && air.lower_vertical == 2);
    return EXIT_SUCCESS;
}
