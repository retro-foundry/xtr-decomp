#ifndef XTR_RACE_DISPLAY_SCRATCH_H
#define XTR_RACE_DISPLAY_SCRATCH_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t tail_source, tail_end, last_word, sprite_buffer, plane_span;
    uint16_t rows;
    uint8_t top;
    bool extend;
} XtrDisplayScratch;

typedef struct {
    uint32_t end, sky_end, ground_end, row_counter, flag_value;
    uint16_t stride, last_red_high, last_red_low, last_color_low;
    bool long_counter;
} XtrGradientScratch;

bool xtr_build_display_scratch(XtrEffectMemory memory, uint32_t display, uint32_t draw_bank,
                               XtrDisplayScratch *result);
bool xtr_fill_gradient_scratch(XtrEffectMemory memory, XtrGradientScratch *result);

#ifdef __cplusplus
}
#endif
#endif
