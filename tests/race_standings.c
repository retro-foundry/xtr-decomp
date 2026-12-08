#include "race_standings.h"

#include <stdlib.h>

int main(void)
{
    XtrRacePlace places[] = {
        {1, 0x101, 1}, {4, 0x203, 400}, {2, 0x200, 0}, {7, 0x203, 400},
        {5, 0x203, UINT32_C(0x80000000)}, {8, 0xffff, 1}, {3, 0x101, 0}, {6, 0x203, 99},
    };
    static const uint16_t order[] = {5, 6, 4, 7, 2, 3, 1, 8};
    xtr_sort_standings(places, sizeof places / sizeof *places);
    for (unsigned i = 0; i < sizeof places / sizeof *places; ++i)
        if (places[i].car != order[i]) return EXIT_FAILURE;
    const uint16_t positions[] = {7, 1, 3, 8, 2, 4, 6, 5};
    if (xtr_leading_human(positions, 8, 0x01u) != 7 ||
        xtr_leading_human(positions, 8, 0x84u) != 3 ||
        xtr_leading_human(positions, 8, 0) != 9)
        return EXIT_FAILURE;
    if (xtr_standings_power_shift(1, 2, 6) != 15 ||
        xtr_standings_power_shift(2, 2, 6) != 2 ||
        xtr_standings_power_shift(6, 2, 6) != 1)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
