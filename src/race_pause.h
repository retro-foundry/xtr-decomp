#ifndef XTR_RACE_PAUSE_H
#define XTR_RACE_PAUSE_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_PAUSE_PAGE = 0x90d708, XTR_PAUSE_TEXT = 0x90d70a, XTR_PAUSE_ROW = 0x90cee6,
    XTR_PAUSE_LEFT = 0x912ba8, XTR_PAUSE_RIGHT = 0x912bac, XTR_PAUSE_FIRE = 0x912bb0,
    XTR_PAUSE_PREVIOUS = 0x912816, XTR_PAUSE_NEXT = 0x9128b2,
    XTR_PAUSE_TOGGLE = 0x911f52, XTR_PAUSE_EXIT = 0x911fb6,
    XTR_PAUSE_LAP_TIMES = 0x8e143c, XTR_PAUSE_LAP_ACTION = 0x91248e,
    XTR_PAUSE_RACE_TYPE = 0x8e1540,
};

typedef struct {
    uint16_t raw_key;
    uint32_t target;
    bool used_stick;
    bool routed;
} XtrRaceKey;

typedef enum {
    XTR_PAUSE_NO_CHANGE,
    XTR_PAUSE_OPEN,
    XTR_PAUSE_RESUME,
    XTR_PAUSE_REPROJECT,
} XtrPauseAction;

typedef struct {
    XtrPauseAction action;
    uint16_t edge, active;
} XtrPauseToggle;

enum { XTR_PAUSE_COLUMNS = 32, XTR_PAUSE_ROWS = 8 };

typedef struct {
    uint32_t text;
    uint16_t page, fps, frame_cap, panorama, dust, laps, race_type;
    uint16_t camera, camera_mode;
} XtrPauseDisplay;

typedef uint8_t (*XtrPauseTextByte)(const void *context, uint32_t address);

void xtr_pause_display_cells(XtrPauseDisplay display, XtrPauseTextByte read, const void *context,
                             uint8_t out[XTR_PAUSE_ROWS][XTR_PAUSE_COLUMNS]);
uint8_t xtr_pause_stick(uint16_t joystick);
XtrRaceKey xtr_poll_race_key(XtrEffectMemory memory, uint16_t joystick, bool fire);
XtrPauseToggle xtr_toggle_pause(XtrEffectMemory memory);
bool xtr_request_race_exit(XtrEffectMemory memory);
uint32_t xtr_open_pause_menu(XtrEffectMemory memory);
void xtr_restore_pause_colors(XtrEffectMemory memory);
void xtr_select_pause_row(XtrEffectMemory memory, int direction);
uint32_t xtr_pause_option(XtrEffectMemory memory, uint32_t table, uint16_t *row);
XtrPauseAction xtr_change_pause_option(XtrEffectMemory memory, uint32_t option);

#ifdef __cplusplus
}
#endif
#endif
