#include "race_random.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    /* The seed immediately after the feedback loop and D0 after scale. */
    static const struct { uint32_t before, after; uint16_t range, draw; } cases[] = {
        {0, 0x65f39332u, 0, 0x9332u},
        {0, 0x652d5853u, 1, 0},
        {1, 2, 2, 0},
        {0x80000000u, 0x652d5853u, 2, 0},
        {0, 0x861d2a6du, 13, 2},
        {0x12345678u, 0x48d159e0u, 3, 1},
        {0x1c90a52fu, 0x794339a5u, 480, 108},
        {0xffffffffu, 0x9a46d5edu, 65535, 0xd5ecu},
        {0x9170ae03u, 0x7e3492d6u, 32768, 0x496bu}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        uint32_t seed = cases[i].before;
        const uint16_t draw = xtr_race_random(&seed, cases[i].range);
        if (seed != cases[i].after || draw != cases[i].draw) {
            fprintf(stderr, "RNG case %u differs\n", i);
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}
