#include "cup_grid.h"

uint32_t xtr_cup_variant_offset(uint16_t cup, uint16_t round, uint16_t preset_set, uint16_t seat)
{
    /* Each season record has up to 12 rounds. Each preset set gives
     * the eight opponent variants for each round. */
    return (uint32_t)cup * 0x2f2u + 0x1d2u +
           ((uint32_t)preset_set * 12u + round) * 8u + seat;
}

XtrCupDriverCopy xtr_cup_driver_copy(uint16_t seat, uint8_t variant)
{
    const uint32_t target = (uint32_t)seat * 44u;
    return (XtrCupDriverCopy){target + (uint32_t)variant * 8u * 44u, target};
}

void xtr_reverse_grid(uint16_t *order, size_t count)
{
    for (size_t i = 0; i < count / 2u; ++i) {
        const size_t other = count - 1u - i;
        const uint16_t saved = order[i];
        order[i] = order[other];
        order[other] = saved;
    }
}

void xtr_sort_cup_points(XtrCupPlace *order, size_t count)
{
    /* The award screen breaks a points tie in original roster order. */
    for (size_t i = 1; i < count; ++i) {
        const XtrCupPlace driver = order[i];
        size_t at = i;
        while (at && (order[at - 1].points ^ 0x8000u) < (driver.points ^ 0x8000u)) {
            order[at] = order[at - 1];
            --at;
        }
        order[at] = driver;
    }
}
