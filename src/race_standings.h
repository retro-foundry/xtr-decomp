#ifndef XTR_RACE_STANDINGS_H
#define XTR_RACE_STANDINGS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t car, progress;
    uint32_t distance;
} XtrRacePlace;

void xtr_sort_standings(XtrRacePlace *places, size_t count);
uint16_t xtr_leading_human(const uint16_t *positions, size_t count, unsigned human_mask);
uint16_t xtr_standings_power_shift(uint16_t leading_human, uint16_t first_limit, uint16_t second_limit);

#ifdef __cplusplus
}
#endif

#endif
