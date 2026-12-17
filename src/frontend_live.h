#ifndef XTR_FRONTEND_LIVE_H
#define XTR_FRONTEND_LIVE_H

#include "competition_flow.h"
#include "frontend_menu_draw.h"
#include "frontend_services.h"
#include "frontend_startup.h"
#include "native_storage.h"
#include "tracker.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    XtrFrontMenuDraw draw;
    XtrFrontServices *services;
    XtrNativeStorage *storage;
    XtrInputFrame *input;
    bool *awaiting_confirm_release;
    XtrCompetitionTrace *trace;
    void (*push_packed)(void *, uint32_t continuation);
    uint32_t (*pop)(void *, bool packed);
    void (*fatal)(void *, const char *reason, uint32_t address);
    void (*service_fault)(void *, const XtrFrontServiceFault *);
    void (*art_fault)(void *, const XtrArtFault *);
    XtrMenuPanels panels;
    XtrAssetFile theme_file;
    XtrMenuTheme theme;
    bool saved, always_autosave;
#ifdef __amigaos__
    const char *link_notice;
    char dial_number[25];
#endif
} XtrFrontendLive;

void xtr_frontend_live_bind(XtrFrontendLive *);
void xtr_frontend_live_close(XtrFrontendLive *);
bool xtr_frontend_live_shutdown(XtrFrontendLive *);
void xtr_frontend_live_boot(XtrFrontendLive *);
void xtr_frontend_live_load_race_sound(XtrFrontendLive *);
bool xtr_frontend_live_step(XtrFrontendLive *);
void xtr_frontend_live_redraw(XtrFrontendLive *);
void xtr_frontend_live_compose(XtrFrontendLive *, uint32_t screen[XTR_MENU_PIXELS]);

#ifdef __cplusplus
}
#endif
#endif
