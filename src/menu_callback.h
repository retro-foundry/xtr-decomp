#ifndef XTR_MENU_CALLBACK_H
#define XTR_MENU_CALLBACK_H

#include "callback_state.h"
#include "menu_ram.h"

static inline void xtr_menu_push(XtrCallbackState *frame, XtrMenuMemory memory, uint32_t address)
{
    frame->a[7] -= 4;
    xtr_menu_write32(memory, frame->a[7], address);
}

static inline uint32_t xtr_menu_pop(XtrCallbackState *frame, XtrMenuMemory memory)
{
    const uint32_t address = xtr_menu_read32(memory, frame->a[7]);
    frame->a[7] += 4;
    return address;
}

static inline void xtr_menu_return(XtrCallbackState *frame, XtrMenuMemory memory)
{
    frame->pc = xtr_menu_pop(frame, memory);
}

static inline void xtr_menu_call_then(XtrCallbackState *frame, XtrMenuMemory memory, uint32_t target, uint32_t resume)
{
    xtr_menu_push(frame, memory, resume);
    frame->pc = target;
}

#endif
