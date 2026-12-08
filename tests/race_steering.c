#include "race_steering.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    const uint16_t speed[] = {128, 129, 500, 800, 1599, 1600, 2399, 2400};
    const uint16_t expected[] = {0, 24, 24, 48, 48, 72, 72, 96};
    for (unsigned i = 0; i < sizeof speed / sizeof *speed; ++i) {
        XtrTurn right = {0, speed[i], 96, 500, true};
        XtrTurn left = {0, (uint16_t)(0u - speed[i]), 96, 500, true};
        CHECK(xtr_apply_turn(&right, false, false).steering == (i != 0));
        CHECK(xtr_apply_turn(&left, true, false).steering == (i != 0));
        CHECK(right.rate == expected[i] && left.rate == (uint16_t)(0u - expected[i]));
    }
    XtrTurn left = {200, 2400, 96, 500, true};
    CHECK(xtr_apply_turn(&left, true, false).reversing && left.rate == 8);
    left = (XtrTurn){200, 2400, 96, 70, false};
    CHECK(xtr_apply_turn(&left, true, false).steering && left.rate == (uint16_t)-96);
    XtrTurn limited = {0, 2400, 96, 96, true};
    CHECK(xtr_apply_turn(&limited, false, false).steering && limited.rate == 0);

    XtrHeading heading = {10, (uint16_t)-513, (uint16_t)-32, 50, true};
    XtrHeadingUpdate update = xtr_integrate_heading(&heading);
    CHECK(heading.heading == 0xb3c0a && heading.speed == (uint16_t)-511);
    CHECK(update.rotation == 1 && update.drag == (uint16_t)-2);
    heading = (XtrHeading){0xb4000 - 10, 600, 16, 20, false};
    update = xtr_integrate_heading(&heading);
    CHECK(heading.heading == 502 && !heading.rate && heading.speed == 600);
    CHECK(!update.rotation && !update.drag);
    heading = (XtrHeading){2000, 600, (uint16_t)-20, 5, false};
    update = xtr_integrate_heading(&heading);
    CHECK(heading.heading == 1360 && heading.rate == (uint16_t)-15 && update.rotation == 1);
    return EXIT_SUCCESS;
}
