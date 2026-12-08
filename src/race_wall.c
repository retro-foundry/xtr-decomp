#include "race_wall.h"

static int signed_word(uint16_t value)
{
    return value & 0x8000u ? (int)value - 0x10000 : value;
}

static XtrWallPoint half_grid(XtrRacePosition point)
{
    return (XtrWallPoint){(uint16_t)(point.x >> 17), (uint16_t)(point.z >> 17)};
}

static uint32_t cell_at(uint32_t grid, XtrWallPoint point)
{
    const unsigned col = point.x >> 8, row = point.z >> 8;
    /* The map addresses rows relative to row 4 and sign extends the
     * doubled word index before scaling to the 16-byte cell records. */
    const uint16_t word_index = (uint16_t)(2u * ((row - 4u) * 32u + col));
    return grid + (uint32_t)(signed_word(word_index) * 8);
}

XtrWallSweep xtr_wall_sweep(uint32_t grid, XtrRacePosition proposed, XtrRacePosition previous)
{
    XtrWallSweep sweep = {.proposed = half_grid(proposed), .previous = half_grid(previous)};
    sweep.first_cell = cell_at(grid, sweep.previous);
    const uint32_t destination = cell_at(grid, sweep.proposed);
    sweep.pending_words = 1; /* Always write the original zero terminator. */
    if (destination == sweep.first_cell)
        return sweep;

    sweep.pending[0] = destination;
    sweep.pending_words = 2;
    const uint32_t delta = destination - sweep.first_cell;
    const bool reversed = (delta & UINT32_C(0x80000000)) != 0;
    const uint16_t separation = (uint16_t)(reversed ? 0u - delta : delta);
    if (separation == 0x210 || separation == 0x1f0) {
        const uint32_t high = reversed ? sweep.first_cell : destination;
        const uint32_t low = reversed ? destination : sweep.first_cell;
        /* A diagonal also examines its two edge-sharing cells, in the
         * original order even when travelling back across the diagonal. */
        const uint32_t neighbour = separation == 0x210 ? 16u : (uint32_t)-16;
        sweep.pending[1] = high - neighbour;
        sweep.pending[2] = low + neighbour;
        sweep.pending_words = 4;
    }
    return sweep;
}

static int difference(uint16_t a, uint16_t b)
{
    return signed_word((uint16_t)(a - (unsigned)b));
}

static bool overlaps_axis(uint16_t a, uint16_t b, uint16_t start, uint16_t end, uint16_t maximum)
{
    const int p = signed_word(a), q = signed_word(b), hi = signed_word(maximum);
    const int s = signed_word(start), e = signed_word(end), lo = s < e ? s : e;
    if (p > hi)
        return q <= hi;
    return p >= lo || q >= lo;
}

static bool within_segment(uint32_t fraction, uint32_t denominator)
{
    if (denominator & UINT32_C(0x80000000))
        return !fraction || fraction >= denominator;
    return fraction <= denominator;
}

/* The sweep tests both segment fractions without division. The original
 * uses signed word deltas but subtracts the products in wrapping longs.
 * Endpoints count, while a parallel or collinear pair is skipped. */
XtrWallContact xtr_wall_contact(XtrWallPoint proposed, XtrWallPoint previous, XtrWall wall)
{
    if (!overlaps_axis(proposed.x, previous.x, wall.start.x, wall.end.x, wall.max_x) ||
        !overlaps_axis(proposed.z, previous.z, wall.start.z, wall.end.z, wall.max_z))
        return (XtrWallContact){0};

    const int dx = difference(previous.x, proposed.x), dz = difference(previous.z, proposed.z);
    const int wx = difference(wall.end.x, wall.start.x), wz = difference(wall.end.z, wall.start.z);
    const int x = difference(proposed.x, wall.start.x), z = difference(proposed.z, wall.start.z);
    const uint32_t denominator = (uint32_t)(dx * wz) - (uint32_t)(dz * wx);
    const uint32_t path_fraction = (uint32_t)(dx * z) - (uint32_t)(dz * x);
    if (!denominator || !within_segment(path_fraction, denominator))
        return (XtrWallContact){0};

    const uint32_t lhs = (uint32_t)(wx * z), rhs = (uint32_t)(wz * x);
    const uint32_t wall_fraction = lhs - rhs;
    if (!within_segment(wall_fraction, denominator))
        return (XtrWallContact){0};
    return (XtrWallContact){true, lhs < rhs, wall_fraction, denominator, rhs, (uint16_t)x};
}

XtrWallGate xtr_wall_gate(uint8_t checkpoint, uint8_t first, uint8_t end)
{
    /* Tagged segments advance only a checkpoint in [first, end). The
     * original compares bytes even though the car field is a word. */
    if ((checkpoint ^ 0x80u) < (first ^ 0x80u))
        return XTR_WALL_GATE_BEFORE;
    return (checkpoint ^ 0x80u) < (end ^ 0x80u) ? XTR_WALL_GATE_ADVANCE : XTR_WALL_GATE_AFTER;
}

XtrWallResponse xtr_wall_response(uint32_t context)
{
    if (!(context & UINT32_C(0x80000000)))
        return XTR_WALL_REBOUND;
    return context == UINT32_MAX ? XTR_WALL_STOP : XTR_WALL_RESET;
}

static int halve(int speed)
{
    return speed < 0 ? -((-speed + 1) / 2) : speed / 2;
}

/* A wall halves the forward speed. The normal-aligned rebound is
 * max(signed abs(speed), 512) minus one more arithmetic half. */
XtrWallRebound xtr_wall_rebound(uint16_t speed, uint16_t contact_counter)
{
    const int current = signed_word(speed);
    int magnitude = current < 0 ? signed_word((uint16_t)(-current)) : current;
    if (magnitude < 512) magnitude = 512;
    const int forward = halve(current);
    return (XtrWallRebound){(uint16_t)forward, (uint16_t)(magnitude - halve(forward)),
                           (uint16_t)(contact_counter - 3u)};
}
