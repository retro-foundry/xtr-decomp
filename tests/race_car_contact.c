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
    return EXIT_SUCCESS;
}
