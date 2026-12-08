#include "race_surface.h"

#define FULL_TURN UINT32_C(0xb4000)
#define HALF_TURN UINT32_C(0x5a000)
#define LONG_SIGN UINT32_C(0x80000000)

static int signed_word(uint16_t word)
{
    return (word & 0x8000u) ? (int)word - 0x10000 : word;
}

static int64_t signed_long(uint32_t word)
{
    return (word & LONG_SIGN) ? (int64_t)word - INT64_C(0x100000000) : word;
}

static bool long_less(uint32_t a, uint32_t b)
{
    return (a ^ LONG_SIGN) < (b ^ LONG_SIGN);
}

static unsigned abs_word(uint16_t word)
{
    return word & 0x8000u ? (uint16_t)(0u - word) : word;
}

/* The map row doubles a wrapped 16-bit byte offset. Negative rows in
 * padded tracks must not be clamped into the first visible row. */
uint32_t xtr_surface_tile_offset(uint32_t x, uint32_t z)
{
    const uint16_t row_times_256 = (uint16_t)(((z >> 21) - 64u) << 8);
    return (uint32_t)row_times_256 * 2u + (x >> 21);
}

XtrSurfaceSpeed xtr_surface_speed(uint16_t speed, uint16_t multiplier, bool coasting)
{
    const uint16_t magnitude = (uint16_t)abs_word(speed);
    uint32_t scaled = ((uint32_t)magnitude * multiplier) >> 10;
    if (coasting)
        scaled = ((uint32_t)(uint16_t)scaled * 1018u) >> 10;
    if (speed & 0x8000u)
        scaled = (scaled & UINT32_C(0xffff0000)) | (uint16_t)(0u - scaled);
    return (XtrSurfaceSpeed){scaled, magnitude, (uint16_t)scaled == 0 && signed_word(speed) > 0};
}

static uint32_t wrap_turn(uint32_t angle)
{
    if (angle & LONG_SIGN)
        return angle + FULL_TURN;
    return angle >= FULL_TURN ? angle - FULL_TURN : angle;
}

static unsigned grip(const XtrTravel *car, uint16_t *speed_penalty)
{
    uint16_t gain = car->tuning;
    *speed_penalty = (uint16_t)(abs_word(car->speed) >> 4);
    if (*speed_penalty <= 100) {
        *speed_penalty >>= 1;
        gain += 70;
    }
    gain = (uint16_t)(gain - *speed_penalty - 180);
    if (car->coasting) gain += 35;
    if (signed_word(gain) < -550) gain = (uint16_t)-550;
    gain = (uint16_t)(gain + car->tyre_grip + car->surface_grip);
    const int value = signed_word(gain);
    return value < 20 ? 20u : value > 1024 ? 1024u : (unsigned)value;
}

XtrTravelUpdate xtr_surface_travel(const XtrTravel *car)
{
    XtrTravelUpdate out = {.travel = car->travel, .speed_adjustment = car->heading};
    if (car->heading != car->travel) {
        out.heading_changed = true;
        /* Across the seam use the shorter arc. Exact half-turn ties use
         * the positive direction, as in the two original branches. */
        out.initial_left = long_less(car->heading, car->travel);
        const uint32_t seam = out.initial_left ? car->heading + HALF_TURN : car->heading - HALF_TURN;
        uint32_t delta = car->heading - car->travel;
        if (out.initial_left) {
            if (long_less(seam, FULL_TURN) && !long_less(car->travel, seam))
                delta += FULL_TURN;
        } else if (!long_less(seam, 0) && long_less(car->travel, seam)) {
            delta -= FULL_TURN;
        }

        uint16_t speed_penalty;
        const unsigned gain = grip(car, &speed_penalty);
        out.speed_adjustment = (seam & UINT32_C(0xffff0000)) | speed_penalty;
        const int64_t product = signed_long((uint32_t)(signed_long(delta) * gain));
        int64_t step = product >= 0 ? product / 1024 : -((-product + 1023) / 1024);
        const unsigned bias = car->opposing_turn ? 128 + 1700 : 128;
        const int64_t difference = signed_long(delta);
        if (difference < 0) {
            step -= bias;
            if (step < difference) step = difference;
        } else {
            step += bias;
            if (step > difference) step = difference;
        }
        out.unrestricted_step = (uint32_t)step;
        if (step < -18432) step = -18432;
        if (step > 18432) step = 18432;
        out.angle_step = (uint32_t)step;
        out.travel = wrap_turn(car->travel + out.angle_step);
    } else {
        out.unrestricted_step = car->heading;
    }

    const uint32_t raw_direction = out.travel >> 8;
    out.direction = (raw_direction & UINT32_C(0xffff0000)) | ((uint16_t)raw_direction >> 2);
    const uint16_t body = (uint16_t)(car->heading >> 8) >> 2;
    const uint16_t travel = (uint16_t)out.direction;
    const uint16_t slip = (uint16_t)(body - (unsigned)travel);
    out.slip = (uint16_t)abs_word(slip);
    out.extend = body < travel || (slip & 0x8000u);
    return out;
}
