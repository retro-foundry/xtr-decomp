#include "race_ai.h"

static int signed_word(uint16_t word)
{
    return (word & 0x8000u) ? (int)word - 0x10000 : word;
}

static unsigned leading_zeros(uint32_t magnitude)
{
    if (!magnitude) return 32;
    unsigned zeros = 0;
    if (!(magnitude >> 16)) { zeros += 16; magnitude <<= 16; }
    if (!(magnitude >> 24)) { zeros += 8; magnitude <<= 8; }
    if (!(magnitude >> 28)) { zeros += 4; magnitude <<= 4; }
    if (!(magnitude >> 30)) { zeros += 2; magnitude <<= 2; }
    return zeros + !(magnitude >> 31);
}

uint16_t xtr_bearing_from_delta(int32_t dx, int32_t dz, XtrAiReadAngle read, void *context)
{
    if (dz == 0)
        return dx < 0 ? 540 : 180;
    if (dx == 0)
        return dz < 0 ? 0 : 360;

    const int32_t slope = (dx * 4096) / dz;
    const bool add_angle = slope < 0;
    const uint32_t magnitude = add_angle ? (uint32_t)-slope : (uint32_t)slope;
    const int32_t scale_entry = (int32_t)(4 * leading_zeros(magnitude)) - 4;
    const unsigned shift = read(context, scale_entry) & 63u;
    const int index = shift < 32 ? signed_word((uint16_t)(magnitude >> shift)) : 0;
    const int offset = signed_word(read(context, scale_entry + 2));
    const uint32_t sample = read(context, offset + 2 * index);
    const unsigned angle = (uint16_t)((sample * 360u) >> 8) >> 5;
    const unsigned base = (dx < 0 ? 360u : 0u) + (add_angle ? 0u : 360u);
    return (uint16_t)(add_angle ? base + angle : base - angle);
}

uint16_t xtr_ai_bearing(uint16_t car_x, uint16_t car_z, uint16_t target_x,
                        uint16_t target_z, XtrAiReadAngle read, void *context)
{
    return xtr_bearing_from_delta(signed_word((uint16_t)(target_x - (car_x >> 1))),
                                  signed_word((uint16_t)(target_z - (car_z >> 1))), read, context);
}

XtrAiDrive xtr_ai_drive(uint16_t target, uint16_t steering_heading,
                        uint16_t speed, uint16_t steering_cap,
                        uint16_t reverse_ticks, uint16_t controls)
{
    XtrAiDrive result = {.controls = controls};
    const bool reverse = signed_word(speed) < 0;
    if (signed_word(reverse_ticks) >= 0) {
        result.controls = 2;
        if (reverse) {
            result.reverse_ticks = (uint16_t)(reverse_ticks - 1);
            result.set_reverse_ticks = true;
        }
        return result;
    }

    const int current = steering_heading >> 2;
    const int bearing = signed_word(target);
    if (bearing == current)
        return result;

    /* Across the seam use the shorter arc. A half-turn tie uses the
     * positive direction, including from a higher heading to a lower one. */
    const int seam = signed_word((uint16_t)(target + (bearing < current ? 360 : -360)));
    const bool positive = bearing < current ? seam < 720 && current >= seam
                                            : seam < 0 || current >= seam;
    const uint16_t delta = (uint16_t)(target - current);
    int error = signed_word(delta);
    if (positive && error < 0)
        error = signed_word((uint16_t)(delta + 720));
    if (!positive) {
        if (error >= 0)
            error = signed_word((uint16_t)(delta - 720));
        error = signed_word((uint16_t)-error);
    }
    if (error <= (reverse ? 2 : 8))
        return result;

    result.controls |= positive != reverse ? 8u : 4u;
    int steering = signed_word((uint16_t)(32 * error));
    if (steering > signed_word(steering_cap))
        steering = signed_word(steering_cap);
    else if (!reverse)
        steering -= steering >= 0 ? steering / 4 : (steering - 3) / 4;
    result.steering = (uint16_t)steering;
    result.set_steering = true;

    if (reverse) {
        if (signed_word((uint16_t)(0u - speed)) > 0x820 && steering > 0x500)
            result.controls ^= 3u;
    } else if (signed_word(speed) > 0x8c0 && steering > 0x800) {
        result.controls ^= 1u;
        if (steering > 0xa00)
            result.controls |= 2u;
    }
    return result;
}
