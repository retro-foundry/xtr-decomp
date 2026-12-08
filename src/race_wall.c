#include "race_wall.h"

static int signed_word(uint16_t value)
{
    return value & 0x8000u ? (int)value - 0x10000 : value;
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
