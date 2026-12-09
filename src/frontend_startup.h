#ifndef XTR_FRONTEND_STARTUP_H
#define XTR_FRONTEND_STARTUP_H

#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_BOOT_PREFERENCES = 0x8785f2,
    XTR_BOOT_EXTENDED_PREFS = 0x87865c,
    XTR_BOOT_DISPLAY_PREFS = 0x878730,
    XTR_BOOT_INPUT_MAP = 0x877eea,
    XTR_BOOT_LAP_RECORDS = 0x878b3c,
    XTR_BOOT_MENU_ART = 0x10000000,
    XTR_BOOT_FONT_ART = 0x10010000,
};

typedef bool (*XtrBootRead)(void *context, const char *name, uint8_t *dest, uint32_t bytes);
typedef uint16_t (*XtrBootEntropy)(void *context);

typedef struct {
    uint16_t value;
    bool carry;
} XtrFrontendRandom;

XtrFrontendRandom xtr_frontend_random(XtrMenuMemory memory, uint16_t word, uint16_t limit);
XtrFrontendRandom xtr_reseed_preferences(XtrMenuMemory memory, XtrBootEntropy entropy, void *context);
void xtr_default_preferences(XtrMenuMemory memory, XtrBootEntropy entropy, void *context);
void xtr_load_preferences(XtrMenuMemory memory, XtrBootRead read, XtrBootEntropy entropy, void *context);
bool xtr_build_competition_menus(XtrMenuMemory memory);
void xtr_install_menu_art_ids(XtrMenuMemory memory);
void xtr_clear_menu_input(XtrMenuMemory memory);
void xtr_request_first_title(XtrMenuMemory memory);
void xtr_begin_title_screen(XtrMenuMemory memory);
void xtr_finish_title_screen(XtrMenuMemory memory);
void xtr_main_menu_ready(XtrMenuMemory memory);

#ifdef __cplusplus
}
#endif
#endif
