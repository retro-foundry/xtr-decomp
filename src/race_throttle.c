#include "race_throttle.h"

static bool reverse_unlocked(const XtrThrottle *car)
{
    /* Signed long comparison in the original, with the deadline inclusive. */
    return (car->reverse_after ^ UINT32_C(0x80000000)) < (car->field ^ UINT32_C(0x80000000));
}

static uint16_t add_speed(uint16_t speed, uint16_t step, bool *extend)
{
    const unsigned sum = (unsigned)speed + step;
    *extend = sum > UINT16_MAX;
    return (uint16_t)sum;
}

static uint16_t sub_speed(uint16_t speed, uint16_t step, bool *extend)
{
    *extend = speed < step;
    return (uint16_t)(speed - (unsigned)step);
}

static uint16_t ai_step(uint16_t step, uint16_t ai_shift)
{
    const unsigned shift = ai_shift & 63u; /* Register-count word LSR. */
    return shift < 16 ? (uint16_t)(step - (step >> shift)) : step;
}

int xtr_throttle_curve_index(const XtrThrottle *car, bool accelerate)
{
    const bool negative = (car->speed & 0x8000u) != 0;
    if (accelerate)
        return negative ? -1 : car->speed >> 8;
    if (negative || (car->speed == 0 && reverse_unlocked(car)))
        return (uint16_t)(0u - car->speed) >> 8;
    return -1;
}

/* The original has separate entry points for throttle/brake alone and
 * with either turn. A turning AI only derates the boost increment. */
XtrThrottleBoundary xtr_throttle_tick(XtrThrottle *car, bool accelerate, bool turning,
                                      uint16_t curve_step, bool extend)
{
    XtrThrottleBoundary out = {.d0 = car->speed, .extend = extend};
    const int curve = xtr_throttle_curve_index(car, accelerate);
    if (curve >= 0) {
        out.d0 = curve_step;
        if (!accelerate) {
            car->speed = sub_speed(car->speed, out.d0, &out.extend);
            return out;
        }
        if (!car->human && !turning) {
            out.ai_derate = true;
            out.d0 = ai_step(out.d0, car->ai_shift);
        }
        car->speed = add_speed(car->speed, out.d0, &out.extend);
        if (car->boosting) {
            if (!car->human && turning) {
                out.ai_derate = true;
                out.d0 = ai_step(out.d0, car->ai_shift);
            }
            out.d0 >>= 1;
            car->speed = add_speed(car->speed, out.d0, &out.extend);
        }
    } else if (accelerate) {
        out.d0 = car->braking_step;
        car->speed = add_speed(car->speed, out.d0, &out.extend);
        if (!(car->speed & 0x8000u))
            car->reverse_after = UINT32_C(0x7fff0000);
    } else if (car->speed != 0) {
        out.d0 = car->braking_step;
        car->speed = sub_speed(car->speed, out.d0, &out.extend);
        if (car->speed == 0 || (car->speed & 0x8000u)) {
            car->speed = 0;
            car->reverse_after = car->field + 9u;
            out.d0_is_deadline = true;
            out.extend = car->reverse_after < car->field;
        }
    }
    return out;
}
