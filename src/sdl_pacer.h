#ifndef XTR_SDL_PACER_H
#define XTR_SDL_PACER_H

#include <stdint.h>

enum { XTR_NS_PER_SECOND = 1000000000 };

typedef struct { unsigned numerator, denominator; } XtrDisplayRate;

typedef struct {
    uint64_t next, whole;
    unsigned rate, remainder, carry;
} XtrPresentClock;

static inline void xtr_present_clock_reset(XtrPresentClock *clock, uint64_t now, XtrDisplayRate rate)
{
    const XtrPresentClock initial = {.next = now, .rate = rate.numerator};
    *clock = initial;
    if (clock->rate) {
        const uint64_t period = (uint64_t)XTR_NS_PER_SECOND * rate.denominator;
        clock->whole = period / clock->rate;
        clock->remainder = (unsigned)(period % clock->rate);
    }
}

static inline void xtr_present_clock_advance(XtrPresentClock *clock, uint64_t now)
{
    if (!clock->rate) return; /* Uncapped, no display deadline. */
    /* Drop a missed slot rather than submitting old images in a burst. */
    if (now - clock->next >= clock->whole) {
        clock->next = now;
        clock->carry = 0;
    }
    const uint64_t fraction = (uint64_t)clock->carry + clock->remainder;
    clock->next += clock->whole + fraction / clock->rate;
    clock->carry = (unsigned)(fraction % clock->rate);
}

#endif
