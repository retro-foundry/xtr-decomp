#ifndef XTR_CALLBACK_STATE_H
#define XTR_CALLBACK_STATE_H

#include "native_words.h"

/* Compatibility slots still used when the C rules call a routine that
 * takes its arguments and continuation in the game's original layout. */
typedef struct {
    uint32_t d[8], a[8], pc;
    uint8_t x, n, z, v, c;
} XtrCallbackState;

static inline uint8_t xtr_callback_flags(const XtrCallbackState *state)
{
    return (uint8_t)((state->x ? XTR_FLAG_EXTEND : 0) | (state->n ? XTR_FLAG_NEGATIVE : 0) |
                     (state->z ? XTR_FLAG_ZERO : 0) | (state->v ? XTR_FLAG_OVERFLOW : 0) |
                     (state->c ? XTR_FLAG_CARRY : 0));
}

static inline void xtr_callback_set_flags(XtrCallbackState *state, uint8_t flags)
{
    state->x = (flags & XTR_FLAG_EXTEND) != 0;
    state->n = (flags & XTR_FLAG_NEGATIVE) != 0;
    state->z = (flags & XTR_FLAG_ZERO) != 0;
    state->v = (flags & XTR_FLAG_OVERFLOW) != 0;
    state->c = (flags & XTR_FLAG_CARRY) != 0;
}

static inline void xtr_callback_keep_x(XtrCallbackState *state, uint8_t flags)
{
    xtr_callback_set_flags(state, (uint8_t)(flags | (state->x ? XTR_FLAG_EXTEND : 0)));
}

static inline void xtr_callback_arithmetic(XtrCallbackState *state, uint8_t flags)
{
    xtr_callback_set_flags(state, (uint8_t)(flags | ((flags & XTR_FLAG_CARRY) ? XTR_FLAG_EXTEND : 0)));
}

#endif
