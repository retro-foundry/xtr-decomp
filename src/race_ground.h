#ifndef XTR_RACE_GROUND_H
#define XTR_RACE_GROUND_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t inherited_surface;
    uint16_t mode, speed, residual, slip;
    uint16_t motion_hint, height, animation_tag, steering;
    uint32_t vertical_state, travel;
    uint8_t cue, sound_stop;
} XtrGroundCar;

typedef enum {
    XTR_GROUND_UNLIFTED,
    XTR_GROUND_MOVING,
    XTR_GROUND_STOPPED
} XtrGroundResult;

XtrGroundResult xtr_ground_effect(XtrGroundCar *car, uint16_t surface, uint16_t field_mask);

#ifdef __cplusplus
}
#endif

#endif
