#ifndef XTR_RACE_CAR_TICK_H
#define XTR_RACE_CAR_TICK_H

#include "callback_state.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_CAR_FIELD_BEGIN = 0x915224, XTR_CAR_DRIVER_BEGIN = 0x915244,
    XTR_CAR_FLIGHT = 0x916360, XTR_CAR_LAND_BOUNCE = 0x916398,
    XTR_CAR_SPIN_TICK = 0x91666e, XTR_CAR_MODE_CLEAR = 0x916700,
    XTR_CAR_WRONG_WAY = 0x916ef6, XTR_CAR_DRIVER_END = 0x91703a,
    XTR_CAR_FIELD_END = 0x917100, XTR_CAR_FIELD_PROGRESS = 0x91710e, XTR_CAR_VIEW_TICK = 0x917120,
    XTR_CAR_VIEW_SETUP = 0x919a3e, XTR_CAR_ROSTER_SETUP = 0x919ace,
};

typedef enum {
    XTR_CAR_TICK_OK, XTR_CAR_TICK_BAD_ENTRY, XTR_CAR_TICK_BAD_ROSTER,
    XTR_CAR_TICK_BAD_DRIVER, XTR_CAR_TICK_BAD_MOTION, XTR_CAR_TICK_BAD_NOTICE, XTR_CAR_TICK_BAD_VIEW,
} XtrCarTickStatus;

XtrCarTickStatus xtr_car_tick(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_car_open_extra_view(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
