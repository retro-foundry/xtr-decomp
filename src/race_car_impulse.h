#ifndef XTR_RACE_CAR_IMPULSE_H
#define XTR_RACE_CAR_IMPULSE_H

#include <stdbool.h>
#include <stdint.h>
#include "race_motion.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t speed, heading, contact_counter;
} XtrImpactCar;

typedef struct {
    uint16_t speed, residual, residual_heading, contact_counter;
    uint16_t braked_half;
} XtrImpactChange;

typedef struct {
    XtrImpactChange self, other;
} XtrCarImpact;

uint16_t xtr_car_relative_heading(uint16_t self, uint16_t other);
XtrCarImpact xtr_car_impact(XtrImpactCar self, XtrImpactCar other, uint16_t cosine);

typedef enum {
    XTR_LEVEL_CLOSE_CRASH,
    XTR_LEVEL_HOLD,
    XTR_LEVEL_IMPACT,
    XTR_LEVEL_SPIN_SELF,
    XTR_LEVEL_SPIN_OTHER
} XtrLevelAction;

typedef struct {
    uint32_t separation;
    bool extend;
    XtrLevelAction action;
} XtrLevelContact;

XtrLevelContact xtr_car_level_contact(XtrRacePosition self, XtrRacePosition other,
                                      uint32_t retry_context, uint16_t self_effect, uint16_t other_effect);
uint32_t xtr_car_spin_start(uint32_t draw);

#ifdef __cplusplus
}
#endif

#endif
