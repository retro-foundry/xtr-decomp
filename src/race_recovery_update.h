#ifndef XTR_RACE_RECOVERY_UPDATE_H
#define XTR_RACE_RECOVERY_UPDATE_H

#include "callback_state.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RECOVERY_LIFT = 0x9163d2, XTR_RECOVERY_BEGIN = 0x9163e8, XTR_RECOVERY_TRAVEL = 0x9164a4,
    XTR_RECOVERY_DROP = 0x916524, XTR_RECOVERY_WAIT_PHASE = 0x916638, XTR_RECOVERY_HAZARD = 0x9166b0,
    XTR_RECOVERY_DELAY_PHASE = 0x9166f4, XTR_RECOVERY_DRIVER_TAIL = 0x916ef6,
};

typedef bool (*XtrRecoveryEffect)(XtrCallbackState *, XtrEffectMemory);
/* Shared item and particle handlers can update the same continuation frame. */
typedef struct {
    XtrRecoveryEffect clear_item, burst, trail;
} XtrRecoveryEffects;

bool xtr_car_recovery_step(XtrCallbackState *frame, XtrEffectMemory memory, const XtrRecoveryEffects *effects);

#ifdef __cplusplus
}
#endif
#endif
