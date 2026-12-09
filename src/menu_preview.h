#ifndef XTR_MENU_PREVIEW_H
#define XTR_MENU_PREVIEW_H

#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_PREVIEW_FINISHED = 0x877b74, XTR_PREVIEW_WORLD_READY = 0x877b75,
    XTR_PREVIEW_WORLD_NAME = 0x876834, XTR_PREVIEW_LAYOUT_NAME = 0x876864,
    XTR_PREVIEW_COURSE = 0x878556,
    XTR_PREVIEW_COURSE_DESCRIPTOR = 0x87862a, XTR_PREVIEW_CANCELLED = 0x87856a,
    XTR_PREVIEW_RECORD_NAME = 0x877c6f, XTR_PREVIEW_TIME_TEXT = 0x877dba,
};

typedef enum {
    XTR_PREVIEW_WAIT, XTR_PREVIEW_LEAVE, XTR_PREVIEW_CANCEL, XTR_PREVIEW_LAYOUT, XTR_PREVIEW_START,
} XtrPreviewAction;

typedef struct {
    uint32_t text;
    uint16_t column, row, style;
    bool centered;
} XtrPreviewLine;

typedef struct {
    uint32_t record;
    uint16_t minutes, seconds, fraction;
} XtrPreviewRecord;

typedef void (*XtrPreviewDraw)(void *context, XtrPreviewLine line);
typedef uint32_t (*XtrPreviewOpen)(void *context, uint32_t course);

void xtr_preview_world_name(XtrMenuMemory memory);
void xtr_preview_layout_name(XtrMenuMemory memory);
void xtr_preview_course_title(XtrMenuMemory memory);
void xtr_preview_activate(XtrMenuMemory memory, bool world_ready);
/* Returns whether the bundled course needed a second open attempt. */
bool xtr_preview_open_course(XtrMenuMemory memory, XtrPreviewOpen open, void *context);
void xtr_preview_leave(XtrMenuMemory memory);
XtrPreviewAction xtr_preview_poll(XtrMenuMemory memory);
unsigned xtr_preview_header(XtrMenuMemory memory, XtrPreviewLine lines[2]);
unsigned xtr_preview_missing_graphics(XtrMenuMemory memory, XtrPreviewLine lines[2]);
unsigned xtr_preview_prompt(bool course_ready, XtrPreviewLine lines[3]);
bool xtr_preview_lap_record(XtrMenuMemory memory, XtrPreviewRecord *record,
                            XtrPreviewDraw draw, void *context);

#ifdef __cplusplus
}
#endif
#endif
