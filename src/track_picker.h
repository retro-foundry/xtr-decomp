#ifndef XTR_TRACK_PICKER_H
#define XTR_TRACK_PICKER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t selected;
    uint16_t count;
    uint16_t cooldown;
    uint32_t primary;
    uint32_t secondary;
} XtrTrackPicker;

typedef enum {
    XTR_PICKER_LOCKED,
    XTR_PICKER_NONE,
    XTR_PICKER_CANCEL,
    XTR_PICKER_INFO,
    XTR_PICKER_CONFIRM_PRIMARY,
    XTR_PICKER_CONFIRM_SECONDARY,
    XTR_PICKER_LEFT,
    XTR_PICKER_WRAP_LEFT,
    XTR_PICKER_RIGHT,
    XTR_PICKER_WRAP_RIGHT
} XtrTrackPickerAction;

XtrTrackPickerAction xtr_track_picker_tick(XtrTrackPicker *picker);

#ifdef __cplusplus
}
#endif

#endif
