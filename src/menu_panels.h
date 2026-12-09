#ifndef XTR_MENU_PANELS_H
#define XTR_MENU_PANELS_H

#include "callback_state.h"
#include "post_race.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_PANEL_MENU_BACKGROUND, XTR_PANEL_CLEAR_TEXT, XTR_PANEL_SPONSOR, XTR_PANEL_LAP_RECORD,
    XTR_PANEL_CUP_AWARD, XTR_PANEL_GAME_OVER, XTR_PANEL_BONUS, XTR_PANEL_AWARD_PLACE, XTR_PANEL_GARAGE_DRIVER,
} XtrMenuPanelArt;

typedef struct {
    XtrInitials initials;
    XtrPostRacePage result_page;
} XtrMenuPanels;

typedef struct {
    XtrMenuMemory memory;
    void *context;
    void (*call)(void *context, uint32_t entry);
    void (*art)(void *context, XtrMenuPanelArt art, unsigned variant);
    XtrPreviewDraw text;
    bool (*glyph)(void *context, unsigned ch, unsigned col, unsigned row, unsigned style);
    void (*save_lap_times)(void *context);
} XtrMenuPanelHost;

typedef struct {
    const char *reason;
    uint32_t address;
} XtrMenuPanelFault;

bool xtr_menu_panel_waiting(uint32_t entry);
XtrMenuPanelFault xtr_menu_panel_step(XtrMenuPanels *panels, XtrCallbackState *frame, const XtrMenuPanelHost *host);

#ifdef __cplusplus
}
#endif
#endif
