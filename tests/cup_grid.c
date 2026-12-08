#include "cup_grid.h"

#include <stdlib.h>

int main(void)
{
    if (xtr_cup_variant_offset(0, 0, 0, 0) != 0x1d2u ||
        xtr_cup_variant_offset(2, 3, 1, 7) != 0x1d2u + 0x5e4u + 127u)
        return EXIT_FAILURE;
    const XtrCupDriverCopy cpu = xtr_cup_driver_copy(5, 2);
    if (cpu.target_offset != 220 || cpu.source_offset != 924)
        return EXIT_FAILURE;
    uint16_t order[] = {6, 4, 8, 5, 2, 0, 7, 1};
    const uint16_t reversed[] = {1, 7, 0, 2, 5, 8, 4, 6};
    xtr_reverse_grid(order, 8);
    for (unsigned i = 0; i < 8; ++i)
        if (order[i] != reversed[i]) return EXIT_FAILURE;
    xtr_reverse_grid(order, 3);
    if (order[0] != 0 || order[1] != 7 || order[2] != 1 || order[3] != 2)
        return EXIT_FAILURE;
    xtr_reverse_grid(NULL, 0);
    XtrCupPlace podium[] = {{4, 11}, {1, 30}, {3, 11}, {7, 0xffffu}, {6, 33}};
    xtr_sort_cup_points(podium, sizeof podium / sizeof *podium);
    if (podium[0].driver != 6 || podium[1].driver != 1 || podium[2].driver != 4 ||
        podium[3].driver != 3 || podium[4].driver != 7)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
