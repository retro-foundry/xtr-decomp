#ifndef XTR_RACE_CONTROL_SCAN_H
#define XTR_RACE_CONTROL_SCAN_H

#include "race_effects.h"

enum { XTR_RACE_DEVICE_MODES = 0x912c2e };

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
    uint8_t parallel_shoulders[2]; /* Local port extension. Bits 0 and 1 are L and R. */
} XtrControlSignals;

typedef struct {
    uint32_t packed;
    uint16_t axis, axis_lines, axis_down, axis_up;
} XtrControlSample;

/* Convert logical Up, Down, Left, Right to the game's two-axis word. */
static inline uint16_t xtr_control_joystick_word(uint16_t control)
{
    const bool left = (control & 4u) != 0, right = (control & 8u) != 0;
    const bool up = (control & 1u) != 0, down = (control & 2u) != 0;
    return (uint16_t)((left ? 0x200 : 0) | (right ? 2 : 0) |
                      (left != up ? 0x100 : 0) | (right != down ? 1 : 0));
}

XtrControlSample xtr_sample_race_controls(XtrEffectMemory memory, const XtrControlSignals *signals);
void xtr_publish_race_keyboard(XtrEffectMemory memory, const uint8_t *held, unsigned key_count, bool escape);

#ifdef __cplusplus
}
#endif
#endif
