#ifndef XTR_FRONTEND_FIELD_H
#define XTR_FRONTEND_FIELD_H

#include "callback_state.h"
#include "control_editor.h"
#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_FRONTEND_SHUTDOWN = 0x86c30c };

typedef struct {
    XtrMenuMemory memory;
    XtrCallbackState *frame;
    XtrInputFrame *latched;
    XtrControlEditor *editor;
    bool *wait_confirm_release;
    const bool *racing;
    uint32_t race_start_stop;
    /* Existing native callbacks, all using memory.context. */
    void (*race)(void *, uint8_t controls);
    void (*redraw)(void *);
    void (*step)(void *);
    void (*shutdown)(void *);
    const uint8_t *stock_controls;
} XtrFrontendField;

bool xtr_frontend_field_boundary(uint32_t pc, bool racing, uint32_t race_start_stop);
/* False means the native callbacks did not reach the next field boundary. */
bool xtr_frontend_tick(const XtrFrontendField *, const XtrInputFrame *, bool course_menu);

#ifdef __cplusplus
}
#endif
#endif
