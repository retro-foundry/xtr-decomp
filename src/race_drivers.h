#ifndef XTR_RACE_DRIVERS_H
#define XTR_RACE_DRIVERS_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned gate_advances, recoveries, items;
} XtrRaceDriverStats;

/* Publish this field's controls for every occupied driver slot. */
void xtr_race_drivers_update(XtrEffectMemory memory, uint32_t local_controls, XtrRaceDriverStats *trace);

#ifdef __cplusplus
}
#endif
#endif
