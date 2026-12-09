#ifndef XTR_RACE_CONTROL_SCAN_H
#define XTR_RACE_CONTROL_SCAN_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* Socket order follows the authored binding table: JOY0, JOY1. */
    uint16_t joystick[2];
    bool fire[2];
    uint8_t serial_pad[2];
    uint16_t pot_lines;
    uint8_t parallel_lines;
    bool parallel_fire[2];
} XtrControlSignals;

typedef struct {
    uint32_t packed;
    uint16_t axis, axis_lines, axis_down, axis_up;
} XtrControlSample;

XtrControlSample xtr_sample_race_controls(XtrEffectMemory memory, const XtrControlSignals *signals);

#ifdef __cplusplus
}
#endif
#endif
