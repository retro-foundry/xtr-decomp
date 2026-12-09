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

typedef struct {
    uint16_t slot, last_slot;
    uint32_t camera_offset;
    bool extra_view;
} XtrViewportCursor;

typedef struct {
    uint16_t columns, rows, dirty_rows, panel_width, panel_height, pitch;
} XtrIndexedViewport;

XtrDrawPose xtr_draw_pose(XtrViewPose view);
XtrDrawPosition xtr_draw_position(uint16_t x, uint16_t z, uint16_t height, bool tall_view);
XtrViewportCursor xtr_first_viewport(uint16_t local_views, uint16_t first_camera, bool extra_view);
bool xtr_next_viewport(XtrViewportCursor *cursor);
uint16_t xtr_viewport_dirty_extent(uint16_t old_rows, uint16_t new_rows);
bool xtr_copy_indexed_viewport(XtrIndexedViewport view, uint8_t *target, const uint8_t *source);

#ifdef __cplusplus
}
#endif

#endif
