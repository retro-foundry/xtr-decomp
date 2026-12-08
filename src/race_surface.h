#ifndef XTR_RACE_SURFACE_H
#define XTR_RACE_SURFACE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t scaled_speed;
    uint16_t magnitude;
    bool set_reverse_deadline;
} XtrSurfaceSpeed;

uint32_t xtr_surface_tile_offset(uint32_t x, uint32_t z);
XtrSurfaceSpeed xtr_surface_speed(uint16_t speed, uint16_t multiplier, bool coasting);

typedef struct {
    uint32_t heading;
    uint32_t travel;
    uint16_t speed;
    uint16_t tuning;
    uint16_t tyre_grip;
    uint16_t surface_grip;
    bool coasting;
    bool opposing_turn;
} XtrTravel;

typedef struct {
    uint32_t travel;
    uint32_t angle_step;
    uint32_t unrestricted_step;
    uint32_t speed_adjustment;
    uint32_t direction;
    uint16_t slip;
    bool heading_changed;
    bool initial_left;
    bool extend;
} XtrTravelUpdate;

XtrTravelUpdate xtr_surface_travel(const XtrTravel *car);

#ifdef __cplusplus
}
#endif

#endif
