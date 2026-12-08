#include "race_random.h"

uint16_t xtr_race_random(uint32_t *seed, uint16_t range)
{
    uint16_t shifts = (uint16_t)(range - 1u);
    uint32_t state = *seed;
    /* One shift per bit of (range - 1), at least one. The original
     * feedback also kicks a zero state out of the all-zero cycle. */
    do {
        const uint32_t previous = state;
        state <<= 1;
        if (!state || (previous & UINT32_C(0x80000000)))
            state ^= UINT32_C(0x652d5853);
        shifts >>= 1;
    } while (shifts);

    *seed = state;
    const uint32_t draw = (uint16_t)state;
    return range ? (uint16_t)((draw * range) >> 16) : (uint16_t)draw;
}
