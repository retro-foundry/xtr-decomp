#ifndef XTR_COURSE_MENU_H
#define XTR_COURSE_MENU_H

#include "callback_state.h"
#include "menu_preview.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_COURSE_PREVIEW_BEGIN = 0x870708, XTR_COURSE_PREVIEW_WAIT = 0x87070c };

typedef struct {
    XtrMenuMemory memory;
    void *context;
    void (*call)(void *context, uint32_t entry);
    void (*background)(void *context, bool picker);
    bool (*preview)(void *context, bool layout, uint32_t filename);
    XtrPreviewDraw text;
    bool (*glyph)(void *context, unsigned ch, unsigned col, unsigned row, unsigned style);
} XtrCourseMenuHost;

typedef struct {
    const char *reason;
    uint32_t address;
} XtrCourseMenuFault;

XtrCourseMenuFault xtr_course_menu_step(XtrCallbackState *frame, const XtrCourseMenuHost *host,
                                       bool *awaiting_confirm_release);

#ifdef __cplusplus
}
#endif
#endif
