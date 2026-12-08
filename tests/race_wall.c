#include "race_wall.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)
#define POINT(x, z) ((XtrWallPoint){(uint16_t)(x), (uint16_t)(z)})

int main(void)
{
    const XtrWall vertical = {POINT(5, 0), POINT(5, 10), 5, 10};
    XtrWallContact hit = xtr_wall_contact(POINT(10, 5), POINT(0, 5), vertical);
    CHECK(hit.hit && hit.wall_fraction == (uint32_t)-50 && hit.denominator == (uint32_t)-100 && hit.extend);
    hit = xtr_wall_contact(POINT(0, 5), POINT(10, 5), vertical);
    CHECK(hit.hit && hit.wall_fraction == 50 && hit.denominator == 100 && hit.extend);
    CHECK(xtr_wall_contact(POINT(5, 0), POINT(0, 0), vertical).hit);
    CHECK(xtr_wall_contact(POINT(0, 10), POINT(5, 10), vertical).hit);
    CHECK(!xtr_wall_contact(POINT(4, 5), POINT(0, 5), vertical).hit);
    CHECK(!xtr_wall_contact(POINT(10, 11), POINT(0, 11), vertical).hit);
    CHECK(!xtr_wall_contact(POINT(5, 5), POINT(5, 8), vertical).hit);
    const XtrWall diagonal = {POINT(-4, -4), POINT(4, 4), 4, 4};
    CHECK(xtr_wall_contact(POINT(4, -4), POINT(-4, 4), diagonal).hit);
    CHECK(!xtr_wall_contact(POINT(0, 1), POINT(2, 4), diagonal).hit);
    CHECK(!xtr_wall_contact(POINT(-2, 0), POINT(-2, -1), diagonal).hit);
    return EXIT_SUCCESS;
}
