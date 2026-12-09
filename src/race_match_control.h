#ifndef XTR_RACE_MATCH_CONTROL_H
#define XTR_RACE_MATCH_CONTROL_H

#include "callback_state.h"
#include "race_control_scan.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_MATCH_READ_CONTROLLERS = 0x911a8a,
    XTR_MATCH_COUNTDOWN = 0x91c726, XTR_MATCH_INSTALL_LIGHTS = 0x91c762, XTR_MATCH_RESTORE_LIGHTS = 0x91c8ae,
    XTR_MATCH_SAMPLE_GRID = 0x91c926, XTR_MATCH_START_CUE = 0x91c98a,
    XTR_MATCH_SHOW_SIGNAL = 0x91c9aa, XTR_MATCH_CLEAR_SIGNAL = 0x91ca12, XTR_MATCH_CLOCK = 0x91ddb6,
};

void xtr_match_tick_clock(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_match_tick_countdown(XtrCallbackState *frame, XtrEffectMemory memory, void (*call)(void *, uint32_t));
/* Action alone is also used when redrawing the current signal for a new viewport. */
bool xtr_match_start_signal(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_match_read_inputs(XtrCallbackState *frame, XtrEffectMemory memory, const XtrControlSignals *signals);
void xtr_match_read_ports(XtrCallbackState *frame, XtrEffectMemory memory, const uint16_t ports[4], bool hold_fire);

#ifdef __cplusplus
}
#endif
#endif
