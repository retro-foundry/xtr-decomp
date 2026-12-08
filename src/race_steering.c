#include "race_steering.h"

static int signed_word(uint16_t word)
{
    return (word & 0x8000u) ? (int)word - 0x10000 : word;
}

static uint16_t negate(uint16_t word, bool *extend)
{
    *extend = word != 0;
    return (uint16_t)(0u - word);
}

static uint16_t subtract(uint16_t word, uint16_t amount, bool *extend)
{
    *extend = word < amount;
    return (uint16_t)(word - (unsigned)amount);
}

static uint16_t add(uint16_t word, uint16_t amount, bool *extend)
{
    const unsigned sum = (unsigned)word + amount;
    *extend = sum > UINT16_MAX;
    return (uint16_t)sum;
}

static uint16_t shift(uint16_t word, unsigned bits, bool *extend)
{
    *extend = (word & (1u << (bits - 1u))) != 0;
    return word >> bits;
}

/* Left/right input at $915362/$9153fa. The same velocity bands limit
 * manual steering in both directions. The AI uses the raw steering step. */
XtrTurnBoundary xtr_apply_turn(XtrTurn *turn, bool left, bool extend)
{
    XtrTurnBoundary out = {.steering = true, .extend = extend};
    if (!turn->human) {
        turn->rate = left ? negate(turn->step, &out.extend) : turn->step;
        out.load_d0 = left;
        out.d0 = turn->rate;
        return out;
    }

    out.load_d0 = out.load_d2_d4 = true;
    out.d0 = left ? subtract(turn->rate, turn->step, &out.extend) :
                   add(turn->rate, turn->step, &out.extend);
    out.reversing = ((out.d0 & 0x8000u) != 0) != left;
    if (out.reversing)
        out.d0 = left ? subtract(out.d0, turn->step, &out.extend) :
                       add(out.d0, turn->step, &out.extend);
    if (left)
        out.d0 = negate(out.d0, &out.extend);

    out.d4 = turn->speed;
    if (out.d4 & 0x8000u)
        out.d4 = negate(out.d4, &out.extend);
    out.d2 = turn->limit;
    const int speed = signed_word(out.d4);
    if (speed < 2400) {
        out.d1 = turn->step;
        out.load_d1 = true;
        if (speed <= 128) {
            out.steering = false;
            return out;
        }
        out.d1 = shift(out.d1, speed < 1600 ? 1u : 2u, &out.extend);
        out.d0 = subtract(out.d0, out.d1, &out.extend);
        if (speed < 800) {
            out.d1 = shift(out.d1, 1, &out.extend);
            out.d0 = subtract(out.d0, out.d1, &out.extend);
        }
        if (speed < 1600)
            out.d2 = shift(out.d2, 1, &out.extend);
        else {
            const uint16_t quarter = shift(out.d2, 2, &out.extend);
            out.d2 = subtract(out.d2, quarter, &out.extend);
        }
    }
    if (signed_word(out.d0) < signed_word(out.d2)) {
        if (left)
            out.d0 = negate(out.d0, &out.extend);
        turn->rate = out.d0;
    }
    return out;
}

static int floor_shift(int value, unsigned shift_bits)
{
    const int scale = 1 << shift_bits;
    return value >= 0 ? value / scale : -((-value + scale - 1) / scale);
}

/* The heading at $5c is wrapped once over its original $b4000 arc.
 * Turning with input slows the car. Without input the wheel recenters. */
XtrHeadingUpdate xtr_integrate_heading(XtrHeading *heading)
{
    const int rate = signed_word(heading->rate);
    if (rate == 0)
        return (XtrHeadingUpdate){0, 0};
    const uint32_t full_turn = UINT32_C(0xb4000);
    heading->heading += (uint32_t)(rate * 32);
    if (heading->heading & UINT32_C(0x80000000))
        heading->heading += full_turn;
    else if (heading->heading >= full_turn)
        heading->heading -= full_turn;
    int drag = 0;
    if (heading->steered) {
        drag = floor_shift(signed_word(heading->speed), 9);
        heading->speed = (uint16_t)(heading->speed - drag);
    } else {
        const uint16_t centered = (uint16_t)(rate < 0 ? rate + heading->centering : rate - heading->centering);
        heading->rate = (signed_word(centered) < 0) == (rate < 0) ? centered : 0;
    }
    return (XtrHeadingUpdate){(uint16_t)-floor_shift(rate, 5), (uint16_t)drag};
}
