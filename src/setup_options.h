#ifndef XTR_SETUP_OPTIONS_H
#define XTR_SETUP_OPTIONS_H

#include "menu_frontend.h"
#include "callback_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_SETUP_LAPS, XTR_SETUP_EFFECTS, XTR_SETUP_BANK, XTR_SETUP_MODULE,
    XTR_SETUP_WEAPONS, XTR_SETUP_EQUAL, XTR_SETUP_ADAPTOR, XTR_SETUP_AUTOSAVE_TIMES,
    XTR_SETUP_AUTOSAVE_SETUP, XTR_SETUP_OPTIONS
} XtrSetupOption;

typedef enum { XTR_SETUP_VALUE, XTR_SETUP_HIGH_LIMIT, XTR_SETUP_BIT } XtrSetupChangeKind;
typedef struct {
    uint16_t before, after;
    XtrSetupChangeKind kind;
} XtrSetupChange;

typedef bool (*XtrSetupWrite)(void *context, const char *name, const uint8_t *bytes, uint32_t size);

enum { XTR_SETUP_SOUND_BANK = 0x876a7e, XTR_SETUP_SOUND_BANK_COUNT = 0x87c8b2 };

XtrSetupChange xtr_setup_adjust(XtrMenuMemory, XtrSetupOption, uint16_t adjustment);
uint32_t xtr_setup_caption(XtrMenuMemory, XtrSetupOption);
bool xtr_setup_frame(XtrCallbackState *, XtrMenuMemory, bool always_autosave);
void xtr_setup_enable_autosave(XtrMenuMemory);
bool xtr_save_setup(XtrMenuMemory, XtrSetupWrite, void *context);
bool xtr_autosave_setup(XtrMenuMemory, XtrSetupWrite, void *context);

#ifdef __cplusplus
}
#endif
#endif
