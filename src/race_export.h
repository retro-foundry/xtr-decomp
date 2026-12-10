#ifndef XTR_RACE_EXPORT_H
#define XTR_RACE_EXPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_RACE_SCREEN_PROFILES = 0x8df6e8, XTR_RACE_SCREEN_PROFILE_BYTES = 0x38a };

typedef struct {
    uint32_t total, stat_a, stat_b;
    uint16_t lap_record, unfinished;
} XtrDriverResult;

typedef struct {
    uint32_t elapsed, stat_a, stat_b;
    uint16_t lap_record;
    bool finished;
} XtrCarResult;

typedef struct { uint16_t driver; bool unfinished_human; } XtrResultGridSlot;

XtrDriverResult xtr_export_driver_result(uint32_t previous_total, uint16_t unfinished, XtrCarResult car);
size_t xtr_finishers_first(const XtrResultGridSlot *grid, size_t count, uint16_t *order, uint16_t *deferred);
bool xtr_publish_race_results(XtrEffectMemory memory, unsigned *deferred);

#ifdef __cplusplus
}
#endif

#endif
