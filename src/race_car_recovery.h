#ifndef XTR_RACE_CAR_RECOVERY_H
#define XTR_RACE_CAR_RECOVERY_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { XTR_RECOVERY_RISE, XTR_RECOVERY_DELAY, XTR_RECOVERY_WAIT } XtrRecoveryHoldMode;
typedef struct {
    uint16_t before, next, phase, phase_marker, reloaded;
    bool depart;
} XtrRecoveryHold;

typedef enum { XTR_HAZARD_NONE, XTR_HAZARD_BURST, XTR_HAZARD_TRAIL } XtrHazardEffect;
typedef struct {
    uint16_t before, next;
    uint32_t art;
    XtrHazardEffect effect;
    bool depart;
} XtrHazardTick;

typedef struct {
    uint32_t angle_division;
    bool arena;
} XtrReturnPlan;

typedef struct {
    uint32_t vector_table, x_vector, z_vector, rear_x, rear_z, field;
    uint16_t old_ticks;
} XtrReturnTravel;

typedef enum { XTR_DROP_HOLD, XTR_DROP_BLOCKED, XTR_DROP_FALL, XTR_DROP_LAND } XtrDropStep;
typedef struct {
    XtrDropStep step;
    uint16_t before, velocity, height, checkpoint, remaining, raised_peer_height;
    uint32_t peer, raised_peer, last_age, best_age, timestamp;
    bool counted_down, scanned, found_age;
} XtrReturnDrop;

XtrRecoveryHold xtr_tick_recovery_hold(XtrEffectMemory memory, uint32_t car, XtrRecoveryHoldMode mode);
XtrHazardTick xtr_tick_hazard_clock(XtrEffectMemory memory, uint32_t car);
void xtr_apply_hazard_height(XtrEffectMemory memory, uint32_t car, uint16_t height);
XtrReturnPlan xtr_start_car_return(XtrEffectMemory memory, uint32_t car);
XtrReturnTravel xtr_tick_return_travel(XtrEffectMemory memory, uint32_t car);
bool xtr_tick_return_drop(XtrEffectMemory memory, uint32_t car, uint32_t projectile_sprite, XtrReturnDrop *drop);

#ifdef __cplusplus
}
#endif
#endif
