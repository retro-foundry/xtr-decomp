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

enum { XTR_STATUS_ART_BYTES = 0x2580, XTR_STATUS_BLANK = 0x901d38 };
typedef struct {
    uint32_t best, last_source, last_destination, next_car;
    uint16_t last_column, blank_columns;
} XtrStatusArt;

bool xtr_update_race_hud(XtrEffectMemory memory, XtrHudUpdate *update);
void xtr_write_race_decimal5(uint8_t digits[5], uint16_t value);
bool xtr_update_best_lap_strip(XtrEffectMemory memory, XtrBestLapStrip *strip);
bool xtr_stage_race_status_art(XtrEffectMemory memory, uint32_t scratch, XtrStatusArt *art);

#ifdef __cplusplus
}
#endif
#endif
