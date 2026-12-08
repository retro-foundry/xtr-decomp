#include "race_ai.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    unsigned reads;
    int offsets[3];
    uint16_t words[3];
} AngleFixture;

static uint16_t read_angle(void *context, int32_t offset)
{
    AngleFixture *fixture = context;
    const unsigned read = fixture->reads++;
    if (read >= 3 || fixture->offsets[read] != offset) {
        fprintf(stderr, "unexpected bearing table read at %+ld\n", (long)offset);
        exit(EXIT_FAILURE);
    }
    return fixture->words[read];
}

int main(void)
{
    static const struct { uint16_t x, z, heading; } bearings[] = {
        {100, 100, 180}, {99, 100, 540}, {100, 99, 0}, {100, 101, 360},
        {101, 101, 270}, {99, 101, 450}, {101, 99, 90}, {99, 99, 630}
    };
    for (unsigned i = 0; i < sizeof bearings / sizeof *bearings; ++i) {
        AngleFixture table = {0, {72, 74, -504}, {10, (uint16_t)-512, 2048}};
        if (xtr_ai_bearing(201, 201, bearings[i].x, bearings[i].z,
                           read_angle, &table) != bearings[i].heading ||
            table.reads != (i < 4 ? 0u : 3u)) {
            fprintf(stderr, "bearing case %u differs\n", i);
            return EXIT_FAILURE;
        }
    }
    /* Truncation to zero still selects the nonnegative-slope subtable,
     * even when the two inputs have opposite signs. */
    AngleFixture zero = {0, {124, 126, 0}, {32, 0, 0}};
    if (xtr_ai_bearing(0, 0, 1, (uint16_t)-8192, read_angle, &zero) != 360 || zero.reads != 3)
        return EXIT_FAILURE;

    static const struct {
        uint16_t target, current, speed, cap, timer, initial, controls, steering, ticks;
        bool set_steering, set_ticks;
    } drives[] = {
        {12, 12, 0, 4096, 65535, 17, 17, 0, 0, false, false},
        {12, 4, 0, 4096, 65535, 1, 1, 0, 0, false, false},
        {715, 4, 0, 4096, 65535, 1, 5, 216, 0, true, false},
        {4, 715, 0, 4096, 65535, 1, 9, 216, 0, true, false},
        {360, 0, 0, 8192, 65535, 1, 9, 8192, 0, true, false},
        {0, 360, 0, 8192, 65535, 1, 9, 8192, 0, true, false},
        {100, 0, 2241, 4096, 65535, 17, 24, 2400, 0, true, false},
        {100, 0, 2241, 2600, 65535, 1, 10, 2600, 0, true, false},
        {100, 0, 2240, 2600, 65535, 1, 9, 2600, 0, true, false},
        {2, 0, (uint16_t)-2080, 4096, 65535, 1, 1, 0, 0, false, false},
        {50, 0, (uint16_t)-2081, 4096, 65535, 1, 6, 1600, 0, true, false},
        {0, 50, (uint16_t)-2080, 4096, 65535, 1, 9, 1600, 0, true, false},
        {50, 0, (uint16_t)-1, 4096, 0, 17, 2, 0, 65535, false, true},
        {50, 0, 1, 4096, 30, 17, 2, 0, 0, false, false}
    };
    for (unsigned i = 0; i < sizeof drives / sizeof *drives; ++i) {
        const XtrAiDrive got = xtr_ai_drive(drives[i].target, (uint16_t)(drives[i].current * 4 + 3),
            drives[i].speed, drives[i].cap, drives[i].timer, drives[i].initial);
        if (got.controls != drives[i].controls || got.steering != drives[i].steering ||
            got.reverse_ticks != drives[i].ticks || got.set_steering != drives[i].set_steering ||
            got.set_reverse_ticks != drives[i].set_ticks) {
            fprintf(stderr, "drive case %u differs\n", i);
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}
