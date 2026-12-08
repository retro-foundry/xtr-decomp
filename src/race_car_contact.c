#include "race_car_contact.h"

static int32_t compare_word(uint16_t a, uint16_t b)
{
    return (int32_t)(a ^ 0x8000u) - (int32_t)(b ^ 0x8000u);
}

static uint16_t half_grid_delta(uint32_t a, uint32_t b)
{
    const uint32_t delta = a - b;
    const uint32_t magnitude = delta & UINT32_C(0x80000000) ? 0u - delta : delta;
    return (uint16_t)(magnitude >> 17);
}

/* Original vehicle footprint test at $913cf6. The bounding box and
 * the circle both exclude exactly touching positions. */
XtrCarContact xtr_car_contact(XtrRacePosition proposed, XtrRacePosition other,
                              uint16_t half_width, uint16_t other_width)
{
    const uint16_t combined = (uint16_t)(half_width + (other_width >> 1));
    const uint16_t x = half_grid_delta(other.x, proposed.x);
    if (compare_word(x, combined) >= 0)
        return (XtrCarContact){0};
    const uint16_t z = half_grid_delta(other.z, proposed.z);
    if (compare_word(z, combined) >= 0)
        return (XtrCarContact){0};
    const uint32_t x_squared = (uint32_t)x * x;
    const uint32_t z_squared = (uint32_t)z * z;
    const uint32_t distance = x_squared + z_squared;
    const uint32_t radius = (uint32_t)combined * combined;
    const uint32_t sign = UINT32_C(0x80000000);
    return (XtrCarContact){(distance ^ sign) < (radius ^ sign), distance < x_squared,
                           distance, z_squared, radius};
}

static void subtract(XtrCarHeightContact *r, uint16_t amount)
{
    r->extend = r->difference < amount;
    r->difference = (uint16_t)(r->difference - (unsigned)amount);
}

static void add(XtrCarHeightContact *r, unsigned amount)
{
    const unsigned sum = r->difference + amount;
    r->extend = sum > UINT16_MAX;
    r->difference = (uint16_t)sum;
}

XtrCarHeightContact xtr_car_height_contact(uint16_t self_height, uint16_t self_extent,
                                          uint16_t other_height, uint16_t other_mode,
                                          uint16_t other_vertical, bool extend)
{
    XtrCarHeightContact result = {.action = XTR_CARS_PASS, .extend = extend};
    if (compare_word(other_mode, 18) > 0)
        return result;
    result.difference = other_height;
    result.changed_difference = true;
    subtract(&result, self_height);
    const bool airborne = other_mode == 18;
    if (!result.difference) {
        result.action = XTR_CARS_SAME_LEVEL;
    } else if (result.difference & 0x8000u) {
        result.action = airborne ? XTR_CARS_HOLD_POSITION : XTR_CARS_SELF_HIGHER;
    } else {
        subtract(&result, self_extent);
        add(&result, 2);
        if (!(result.difference & 0x8000u))
            return result;
        add(&result, 8);
        if (result.difference & 0x8000u)
            result.action = airborne ? XTR_CARS_HOLD_POSITION : XTR_CARS_SAME_LEVEL;
        else if (other_vertical & 0x8000u)
            result.action = XTR_CARS_OTHER_DESCENDING;
        else
            result.action = airborne ? XTR_CARS_HOLD_POSITION : XTR_CARS_OTHER_RISING;
    }
    return result;
}
