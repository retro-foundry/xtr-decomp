#include "race_car_contact.h"

XtrCarPeer xtr_next_car_peer(uint32_t car, uint16_t counter)
{
    /* $9141a4: attempt the next peer unless the low-word counter
     * has exhausted the list. The next record is computed in either case. */
    const uint16_t next = (uint16_t)(counter - 1u);
    return (XtrCarPeer){.car = car + 0xe2, .counter = next, .has_peer = next != UINT16_MAX};
}

static int32_t compare_word(uint16_t a, uint16_t b)
{
    return (int32_t)(a ^ 0x8000u) - (int32_t)(b ^ 0x8000u);
}

static uint32_t position_gap(uint32_t a, uint32_t b)
{
    const uint32_t delta = a - b;
    return delta & UINT32_C(0x80000000) ? 0u - delta : delta;
}

/* Original vehicle footprint test at $913cf6. The bounding box and
 * the circle both exclude exactly touching positions. */
XtrCarContact xtr_car_contact(XtrRacePosition proposed, XtrRacePosition other,
                              uint16_t half_width, uint16_t other_width)
{
    const uint16_t combined = (uint16_t)(half_width + (other_width >> 1));
    if (combined & 0x8000u)
        return (XtrCarContact){0};
    /* Shift the bound instead of each gap so rejected peers do not
       need to convert their coordinates to the half grid. */
    const uint32_t bound = (uint32_t)combined << 17;
    const uint32_t dx = position_gap(other.x, proposed.x);
    if (dx >= bound)
        return (XtrCarContact){0};
    const uint32_t dz = position_gap(other.z, proposed.z);
    if (dz >= bound)
        return (XtrCarContact){0};
    const uint16_t x = (uint16_t)(dx >> 17), z = (uint16_t)(dz >> 17);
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

XtrHigherCarContact xtr_car_higher_contact(uint16_t difference, uint16_t other_extent,
                                         uint16_t self_vertical)
{
    XtrCarHeightContact interval = {.difference = (uint16_t)(0u - difference)};
    subtract(&interval, other_extent);
    add(&interval, 2);
    if (!(interval.difference & 0x8000u))
        return (XtrHigherCarContact){interval.difference, interval.extend, XTR_CARS_PASS};
    add(&interval, 8);
    return (XtrHigherCarContact){
        interval.difference, interval.extend,
        interval.difference & 0x8000u ? XTR_CARS_SAME_LEVEL :
        self_vertical & 0x8000u ? XTR_CARS_OTHER_DESCENDING : XTR_CARS_OTHER_RISING
    };
}

XtrAirImpact xtr_car_air_impact(uint16_t lower_vertical, uint16_t upper_vertical,
                              uint16_t lower_mode, uint16_t lower_effect, bool falling)
{
    if (!falling) {
        /* The lower car reverses its vertical velocity after imparting
         * the original value to the upper car. */
        return (XtrAirImpact){(uint16_t)(0u - lower_vertical),
                             (uint16_t)(upper_vertical + lower_vertical),
                             lower_vertical, lower_vertical != 0, XTR_AIR_BOUNCE};
    }
    if (lower_effect != UINT16_C(0xfffb))
        return (XtrAirImpact){2, upper_vertical, 0, false, XTR_AIR_CRASH_LOWER};

    const bool transfer = lower_mode == 12;
    const unsigned sum = (unsigned)lower_vertical + upper_vertical;
    return (XtrAirImpact){transfer ? (uint16_t)sum : lower_vertical,
                         (uint16_t)(0u - upper_vertical), upper_vertical,
                         transfer ? sum > UINT16_MAX : upper_vertical != 0,
                         XTR_AIR_REFLECT};
}
