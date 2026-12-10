#ifndef XTR_FRONTEND_ART_H
#define XTR_FRONTEND_ART_H

#include "asset_files.h"
#include "menu_panels.h"
#include "menu_present.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XtrFrontendArt XtrFrontendArt;
typedef struct {
    XtrFileStatus status;
    const char *reason;
    char name[128];
} XtrArtFault;

XtrArtFault xtr_frontend_art_open(XtrFrontendArt **out, const char *root);
void xtr_frontend_art_close(XtrFrontendArt *);
void xtr_frontend_art_background(XtrFrontendArt *, XtrMenuScene);
XtrMenuScene xtr_frontend_art_scene(const XtrFrontendArt *);
XtrArtFault xtr_frontend_art_preview(XtrFrontendArt *, const char *asset, bool layout, bool *ready);
XtrArtFault xtr_frontend_art_panel(XtrFrontendArt *, XtrMenuPanelArt, unsigned variant);
XtrArtFault xtr_frontend_art_control_icon(XtrFrontendArt *, unsigned image);
void xtr_frontend_art_clear_icon(XtrFrontendArt *);
void xtr_frontend_art_clear_text(XtrFrontendArt *);
bool xtr_frontend_art_glyph(XtrFrontendArt *, unsigned ch, unsigned col, unsigned row, unsigned style);
bool xtr_frontend_art_buttons(XtrFrontendArt *, unsigned selected, unsigned mode);
void xtr_frontend_art_hide_button(XtrFrontendArt *, unsigned button);
unsigned xtr_frontend_art_cup_place(const XtrFrontendArt *);
void xtr_frontend_art_compose(const XtrFrontendArt *, uint32_t screen[XTR_MENU_PIXELS], const XtrDriverGrid *);

#ifdef __cplusplus
}
#endif
#endif
