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

typedef struct {
    uint32_t end, last_source, last_destination;
    uint8_t last_glyph, last_pixel;
    bool arena;
} XtrBestLapStrip;

bool xtr_update_race_hud(XtrEffectMemory memory, XtrHudUpdate *update);
bool xtr_update_best_lap_strip(XtrEffectMemory memory, XtrBestLapStrip *strip);

#ifdef __cplusplus
}
#endif
#endif
