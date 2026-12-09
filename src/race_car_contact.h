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

typedef struct {
    uint32_t car;
    uint16_t counter;
    bool has_peer;
} XtrCarPeer;

XtrCarPeer xtr_next_car_peer(uint32_t car, uint16_t counter);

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

typedef struct {
    uint16_t difference;
    bool extend;
    XtrCarHeightAction action;
} XtrHigherCarContact;

/* Resolves the mirrored height test when the moving car is higher. */
XtrHigherCarContact xtr_car_higher_contact(uint16_t difference, uint16_t other_extent,
                                         uint16_t self_vertical);

typedef enum {
    XTR_AIR_BOUNCE,
    XTR_AIR_REFLECT,
    XTR_AIR_CRASH_LOWER
} XtrAirResponse;

typedef struct {
    uint16_t lower_vertical, upper_vertical, transferred;
    bool extend;
    XtrAirResponse response;
} XtrAirImpact;

XtrAirImpact xtr_car_air_impact(uint16_t lower_vertical, uint16_t upper_vertical,
                              uint16_t lower_mode, uint16_t lower_effect, bool falling);

#ifdef __cplusplus
}
#endif

#endif
