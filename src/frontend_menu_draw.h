#ifndef XTR_FRONTEND_MENU_DRAW_H
#define XTR_FRONTEND_MENU_DRAW_H

#include "control_editor.h"
#include "frontend_art.h"
#include "menu_text.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_CONTROLS_OPEN = 0x86ea84, XTR_CONTROLS_PLAYER = 0x871b90, XTR_CONTROLS_DEVICE = 0x871bee,
    XTR_CONTROLS_TYPE = 0x871d42, XTR_CONTROLS_THROTTLE = 0x871db0, XTR_CONTROLS_STEER = 0x871dd0,
    XTR_CONTROLS_BIND = 0x871df0, XTR_CONTROLS_EXIT = 0x871e02,
    XTR_CONTROLS_CAPTION_PLAYER = 0x871e1e, XTR_CONTROLS_CAPTION_DEVICE = 0x871e42,
    XTR_CONTROLS_CAPTION_TYPE = 0x871e64, XTR_CONTROLS_CAPTION_THROTTLE = 0x871e88, XTR_CONTROLS_CAPTION_STEER = 0x871eac,
};

typedef struct {
    XtrMenuMemory memory;
    XtrCallbackState *frame;
    XtrFrontendArt *art;
    XtrControlEditor *editor;
    void (*call)(void *, uint32_t);
} XtrFrontMenuDraw;

typedef struct {
    XtrMenuTextFault text;
    XtrArtFault art;
} XtrFrontMenuFault;

XtrFrontMenuFault xtr_front_menu_rows(const XtrFrontMenuDraw *);
XtrMenuTextFault xtr_front_menu_text(const XtrFrontMenuDraw *);
XtrMenuTextFault xtr_front_menu_line(const XtrFrontMenuDraw *, XtrPreviewLine);
XtrMenuTextFault xtr_front_menu_credits(const XtrFrontMenuDraw *);
bool xtr_front_menu_controls(const XtrFrontMenuDraw *, uint32_t entry);

#ifdef __cplusplus
}
#endif
#endif
