#ifndef XTR_RACE_DRIVING_H
#define XTR_RACE_DRIVING_H

#include "callback_state.h"
#include "race_items.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_DRIVE_ACCELERATE = 0x9152a4, XTR_DRIVE_BRAKE = 0x915304,
    XTR_DRIVE_STEER_LEFT = 0x915362, XTR_DRIVE_STEER_RIGHT = 0x9153fa,
    XTR_DRIVE_ACCELERATE_LEFT = 0x91548a, XTR_DRIVE_ACCELERATE_RIGHT = 0x9154ea,
    XTR_DRIVE_BRAKE_LEFT = 0x91554a, XTR_DRIVE_BRAKE_RIGHT = 0x9155a8,
    XTR_DRIVE_ITEM = 0x915646, XTR_DRIVE_HEADING = 0x9162d8, XTR_DRIVE_MOTION = 0x91633e,
    XTR_DRIVE_BOOST = 0x9166e8, XTR_DRIVE_SURFACE = 0x916704, XTR_DRIVE_SPRAY = 0x9168ea,
    XTR_DRIVE_GROUND = 0x916b24, XTR_DRIVE_PICKUP = 0x916c24,
};

typedef enum {
    XTR_DRIVING_OK, XTR_DRIVING_BAD_ENTRY, XTR_DRIVING_BAD_MATERIAL,
    XTR_DRIVING_BAD_PICKUP, XTR_DRIVING_BAD_SPRAY,
} XtrDrivingStatus;

XtrDrivingStatus xtr_drive_car_step(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_drive_emit_trail(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_drive_collect_pickup(XtrCallbackState *frame, XtrEffectMemory memory, XtrSurfacePickup *result);
bool xtr_drive_select_item(XtrCallbackState *frame, XtrEffectMemory memory, bool forced);
bool xtr_drive_redraw_item(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
