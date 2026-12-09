#ifndef XTR_TRACK_PICKER_H
#define XTR_TRACK_PICKER_H

#include "menu_preview.h"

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

enum {
    XTR_PICKER_SELECTED = 0x877c32, XTR_PICKER_COUNT = 0x87c8ae,
    XTR_PICKER_DONE = 0x877c38, XTR_PICKER_INPUT_COOLDOWN = 0x878b30,
    XTR_PICKER_CATALOGUE = 0x88096c, XTR_PICKER_CATALOGUE_SCRATCH = 0x87c88e,
    XTR_PICKER_ENTRY_BYTES = 36,
};

typedef struct {
    uint16_t kind, filter;
    uint8_t rule;
} XtrTrackCatalogueQuery;

XtrTrackCatalogueQuery xtr_track_picker_query(XtrMenuMemory memory);
void xtr_track_picker_loaded(XtrMenuMemory memory, uint16_t count);
void xtr_track_picker_header(XtrPreviewDraw draw, void *context);
void xtr_track_picker_name(XtrMenuMemory memory, XtrPreviewDraw draw, void *context);
void xtr_track_picker_activate(XtrMenuMemory memory);
uint32_t xtr_track_picker_finish(XtrMenuMemory memory);
XtrTrackPickerAction xtr_track_picker_tick(XtrTrackPicker *picker);

#ifdef __cplusplus
}
#endif

#endif
