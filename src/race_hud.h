#ifndef XTR_RACE_HUD_H
#define XTR_RACE_HUD_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t next_car;
    uint16_t car_count;
    bool arena;
} XtrHudUpdate;

bool xtr_update_race_hud(XtrEffectMemory memory, XtrHudUpdate *update);

#ifdef __cplusplus
}
#endif
#endif
