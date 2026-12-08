#ifndef XTR_RACE_CAR_IMPULSE_H
#define XTR_RACE_CAR_IMPULSE_H

#include <stdint.h>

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

#ifdef __cplusplus
}
#endif

#endif
