#ifndef XTR_RACE_VIEW_POSE_H
#define XTR_RACE_VIEW_POSE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t x, z, yaw;
    uint16_t body_direction, travel_direction, steering;
} XtrViewPose;

typedef struct {
    uint16_t x, z, yaw;
    uint16_t body_direction, slip, lean;
} XtrDrawPose;

typedef struct {
    uint16_t x, z, height;
} XtrDrawPosition;

XtrDrawPose xtr_draw_pose(XtrViewPose view);
XtrDrawPosition xtr_draw_position(uint16_t x, uint16_t z, uint16_t height, bool tall_view);

#ifdef __cplusplus
}
#endif

#endif
