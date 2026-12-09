#ifndef XTR_RACE_UI_STEP_H
#define XTR_RACE_UI_STEP_H

#include "race_display_config.h"
#include "race_pause.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_UI_PAUSE_STICK = 0x8ddd3c, XTR_UI_READ_KEY = 0x911dcc,
    XTR_UI_ROW_UP = 0x912732, XTR_UI_ROW_DOWN = 0x9127a0,
    XTR_UI_OPTION_LEFT = 0x912952, XTR_UI_OPTION_RIGHT = 0x912968, XTR_UI_OPTION_FIRE = 0x91297e,
    XTR_UI_PAUSE_OPEN = 0x91d494, XTR_UI_PAUSE_COLORS = 0x91d5a0, XTR_UI_PAUSE_REFRESH = 0x91ae64,
    XTR_UI_HUD = 0x91ddf2, XTR_UI_BEST_LAP = 0x917fde,
};

/* Inputs are the current logical joystick word and its Fire state. */
XtrEffectFault xtr_race_ui_step(XtrCallbackState *frame, const XtrDisplayConfig *display, uint16_t stick, bool fire);
bool xtr_race_update_hud(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_race_update_best_lap(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
