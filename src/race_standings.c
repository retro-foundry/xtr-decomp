#include "race_standings.h"

#include <stdbool.h>

static bool less_word(uint16_t a, uint16_t b)
{
    return (a ^ 0x8000u) < (b ^ 0x8000u);
}

static bool ahead(XtrRacePlace a, XtrRacePlace b)
{
    if (a.progress != b.progress)
        return less_word(b.progress, a.progress);
    return (a.distance ^ UINT32_C(0x80000000)) < (b.distance ^ UINT32_C(0x80000000));
}

void xtr_sort_standings(XtrRacePlace *places, size_t count)
{
    /* Cars on the same lap and checkpoint compare their squared distance
     * to the next gate. Exact ties retain the previous table order. */
    for (size_t i = 1; i < count; ++i) {
        const XtrRacePlace car = places[i];
        size_t j = i;
        while (j && ahead(car, places[j - 1])) {
            places[j] = places[j - 1];
            --j;
        }
        places[j] = car;
    }
}

uint16_t xtr_leading_human(const uint16_t *positions, size_t count, unsigned human_mask)
{
    uint16_t leading = 9;
    for (size_t i = 0; i < count && human_mask; ++i, human_mask >>= 1) {
        if ((human_mask & 1u) && less_word(positions[i], leading))
            leading = positions[i];
    }
    return leading;
}

uint16_t xtr_standings_power_shift(uint16_t leading_human, uint16_t first_limit, uint16_t second_limit)
{
    if (less_word(leading_human, first_limit))
        return 15;
    return less_word(leading_human, second_limit) ? 2 : 1;
}
