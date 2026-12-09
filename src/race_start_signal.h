#ifndef XTR_RACE_START_SIGNAL_H
#define XTR_RACE_START_SIGNAL_H

#include "launch_input.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t car;
    uint16_t remaining, phase, ticks, latch;
    uint8_t controls;
    bool sampled_human, stopped_at_computer;
    XtrLaunchEdge edge;
} XtrLaunchGrid;

typedef struct {
    uint32_t first, second, art, last_pixels;
    uint16_t stride, offset;
} XtrSignalStrips;

typedef struct {
    uint32_t first, second, display_first, display_second, saved;
    uint16_t last_color;
} XtrSignalPalette;

bool xtr_sample_launch_grid(XtrEffectMemory memory, XtrLaunchGrid *grid);
uint32_t xtr_broadcast_start_cue(XtrEffectMemory memory, uint8_t cue);
bool xtr_draw_signal_strips(XtrEffectMemory memory, uint16_t signal, bool clear, XtrSignalStrips *strips);
XtrSignalPalette xtr_swap_signal_palette(XtrEffectMemory memory, bool restore);

#ifdef __cplusplus
}
#endif
#endif
