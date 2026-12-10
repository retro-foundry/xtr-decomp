#ifndef XTR_RACE_EXTRA_VIEW_H
#define XTR_RACE_EXTRA_VIEW_H

#include "race_ai.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_PRIMARY_CAR = 0x8e16da, XTR_EXTRA_VIEW_RECORD = 0x8e1dea, XTR_EXTRA_VIEW_CONFIG = 0x8e1ecc,
       XTR_RACE_LOCAL_VIEWS = 0x8e141c, XTR_RACE_MAX_LOCAL_VIEWS = 4 };

typedef enum {
    XTR_CAMERA_RESET = 0x917296,
    XTR_CAMERA_CYCLE = 0x91733e,
    XTR_CAMERA_ROTATE_LEFT = 0x9173de, XTR_CAMERA_ROTATE_RIGHT = 0x917410,
    XTR_CAMERA_ZOOM_IN = 0x91743c, XTR_CAMERA_ZOOM_OUT = 0x91746e,
    XTR_CAMERA_NEXT = 0x9174a0, XTR_CAMERA_PREVIOUS = 0x917510,
} XtrCameraOption;

typedef enum {
    XTR_CAMERA_UNCHANGED, XTR_CAMERA_UPDATED, XTR_CAMERA_RELAYOUT, XTR_CAMERA_BAD_SOURCE
} XtrCameraChange;

typedef struct {
    uint32_t rear_x, rear_z, x_vector, z_vector, travel_heading;
    uint16_t yaw, distance;
    bool extend;
} XtrFollowView;

typedef struct {
    XtrBearingLookup lookup;
    uint32_t points, best_distance, last_distance, last_z_squared;
    uint16_t count, point, dx, dz, x, z, yaw;
} XtrTracksideView;

typedef struct {
    uint32_t source;
    uint16_t mode;
    XtrFollowView follow;
    XtrTracksideView trackside;
} XtrExtraView;

bool xtr_update_extra_view(XtrEffectMemory memory, XtrExtraView *view);
XtrCameraChange xtr_change_extra_view(XtrEffectMemory memory, XtrCameraOption option, bool edge);
uint16_t xtr_prepare_extra_view(XtrEffectMemory memory);
bool xtr_extra_view_enabled(XtrEffectMemory memory);
uint16_t xtr_race_checkpoint_count(XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
