#ifndef XTR_RACE_CAR_CONTACT_H
#define XTR_RACE_CAR_CONTACT_H

#include <stdbool.h>
#include <stdint.h>

#include "race_motion.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool overlap;
    bool extend;
    uint32_t distance_squared, z_squared, radius_squared;
} XtrCarContact;

XtrCarContact xtr_car_contact(XtrRacePosition proposed, XtrRacePosition other,
                              uint16_t half_width, uint16_t other_width);

typedef enum {
    XTR_CARS_PASS,
    XTR_CARS_SAME_LEVEL,
    XTR_CARS_SELF_HIGHER,
    XTR_CARS_HOLD_POSITION,
    XTR_CARS_OTHER_DESCENDING,
    XTR_CARS_OTHER_RISING
} XtrCarHeightAction;

typedef struct {
    XtrCarHeightAction action;
    uint16_t difference;
    bool changed_difference;
    bool extend;
} XtrCarHeightContact;

XtrCarHeightContact xtr_car_height_contact(uint16_t self_height, uint16_t self_extent,
                                          uint16_t other_height, uint16_t other_mode,
                                          uint16_t other_vertical, bool extend);

#ifdef __cplusplus
}
#endif

#endif
