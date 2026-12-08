#ifndef XTR_RACE_RANDOM_H
#define XTR_RACE_RANDOM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Advances the original race RNG and returns the original word draw.
 * A range of zero requests its unscaled low word. */
uint16_t xtr_race_random(uint32_t *seed, uint16_t range);

#ifdef __cplusplus
}
#endif

#endif
