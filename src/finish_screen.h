#ifndef XTR_FINISH_SCREEN_H
#define XTR_FINISH_SCREEN_H

#include "menu_preview.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { XTR_FINISH_AWARD, XTR_FINISH_UNQUALIFIED, XTR_FINISH_BONUS } XtrFinishScreen;

typedef struct {
    XtrPreviewLine caption;
    unsigned place;
    bool has_caption;
} XtrFinishPresentation;

XtrFinishPresentation xtr_begin_finish_screen(XtrMenuMemory memory, XtrFinishScreen screen);
bool xtr_finish_screen_confirmed(XtrMenuMemory memory, XtrFinishScreen screen);
void xtr_close_finish_screen(XtrMenuMemory memory, XtrFinishScreen screen);

#ifdef __cplusplus
}
#endif
#endif
