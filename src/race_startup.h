#ifndef XTR_RACE_STARTUP_H
#define XTR_RACE_STARTUP_H

#include "race_effect_tick.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RACE_IMPORT_SETTINGS = 0x918c9a, XTR_RACE_BIND_COURSE = 0x919334,
    XTR_RACE_PLACE_GRID = 0x91974c, XTR_RACE_BUILD_ROSTER = 0x919ace,
    XTR_RACE_STATUS_ART = 0x919d54,
};

/* The menu supplies the settings and loaded course. These stages apply
 * them to the race's packed records before display and sound start. */
XtrEffectFault xtr_race_import_settings(XtrCallbackState *state, XtrEffectMemory memory, const uint8_t *controls);
XtrEffectFault xtr_race_bind_course(XtrCallbackState *state, XtrEffectMemory memory);
XtrEffectFault xtr_race_place_grid(XtrCallbackState *state, XtrEffectMemory memory);
XtrEffectFault xtr_race_build_roster(XtrCallbackState *state, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
