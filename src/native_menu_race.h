#ifndef XTR_NATIVE_MENU_RACE_H
#define XTR_NATIVE_MENU_RACE_H

#include "callback_state.h"
#include "menu_race.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_MENU_RACE_PREPARE = 0x8740d6, XTR_MENU_RACE_START = 0x874162, XTR_MENU_RACE_RESUME = 0x874194,
    XTR_MENU_RACE_ERROR_RETURN = 0x874206, XTR_MENU_RACE_ERROR_SHOW = 0x874208,
    XTR_MENU_RACE_ERROR_WAIT = 0x8742b2, XTR_MENU_RACE_CLEAR_KEYS = 0x875d4a,
};

typedef struct {
    XtrMenuMemory memory;
    XtrCallbackState *frame;
    void (*call)(void *, uint32_t);
    void (*load_module)(void *);
} XtrNativeMenuRace;

bool xtr_native_menu_race_service(const XtrNativeMenuRace *, XtrMenuRaceOperation);
void xtr_native_menu_race_load_sound(const XtrNativeMenuRace *);
bool xtr_native_menu_race_step(const XtrNativeMenuRace *);

#ifdef __cplusplus
}
#endif
#endif
