#include "race_object_motion.h"

static uint16_t read16(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] << 8 | data[1]);
}

static void write16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)(value >> 8);
    data[1] = (uint8_t)value;
}

static int32_t signed_word(uint16_t word)
{
    return word & 0x8000u ? (int32_t)word - 65536 : word;
}

static uint16_t add_word(uint16_t left, uint16_t right, XtrPrototypeTick *tick)
{
    const uint32_t sum = (uint32_t)left + right;
    tick->carry = sum > UINT16_MAX;
    return (uint16_t)sum;
}

static void advance_axis(uint8_t *axis, XtrPrototypeTick *tick)
{
    const uint16_t step = read16(axis + 6);
    if (!step)
        return;
    uint16_t position = add_word(read16(axis), step, tick);
    const uint16_t minimum = read16(axis + 2), maximum = read16(axis + 4);
    /* The sign test follows word wrapping. At either endpoint the
     * prototype clamps and reverses without reflecting the overshoot. */
    if (signed_word(position) <= signed_word(minimum) || signed_word(position) >= signed_word(maximum)) {
        position = signed_word(position) <= signed_word(minimum) ? minimum : maximum;
        write16(axis + 6, (uint16_t)(0u - step));
        tick->carry = true;
    }
    write16(axis, position);
    tick->secondary_word = position;
    tick->secondary_written = true;
}

XtrPrototypeTick xtr_tick_course_prototype(uint8_t prototype[XTR_COURSE_PROTOTYPE_BYTES], bool carry)
{
    /* $918122: every placed instance using a prototype shares these
     * offsets and the same vertical cycle. */
    XtrPrototypeTick tick = {.carry = carry};
    advance_axis(prototype, &tick);
    advance_axis(prototype + 8, &tick);

    uint8_t *vertical = prototype + 16;
    uint16_t height = read16(vertical);
    if (height & 0x8000u) {
        height = add_word(height, 1, &tick);
    } else {
        const uint16_t velocity = read16(vertical + 4);
        tick.secondary_word = velocity;
        tick.secondary_written = true;
        if (!velocity) {
            tick.height = height;
            return tick;
        }
        if (velocity & 0x8000u) {
            const uint16_t fall_speed = read16(vertical + 6);
            tick.carry = height < fall_speed;
            height = (uint16_t)(height - fall_speed);
            if (height & 0x8000u) {
                /* The below-ground word doubles as the original recovery timer. */
                height = 0xffba;
                write16(vertical + 4, (uint16_t)(0u - velocity));
                tick.height_register_reset = true;
                tick.carry = true;
            }
        } else {
            height = add_word(height, velocity, &tick);
            const uint16_t ceiling = read16(vertical + 2);
            if (signed_word(height) > signed_word(ceiling)) {
                height = ceiling;
                write16(vertical + 4, (uint16_t)(0u - velocity));
                tick.carry = true;
            }
        }
    }
    write16(vertical, height);
    tick.height = height;
    return tick;
}

XtrShapeTick xtr_tick_course_shape(uint8_t header[XTR_COURSE_SHAPE_HEADER_BYTES])
{
    /* $9181da: the signed frame comparison only happens when the
     * frame timer reaches zero. A zero timer otherwise wraps as a word. */
    const uint16_t remaining = read16(header + 6);
    const uint16_t next = (uint16_t)(remaining - 1u);
    if (next) {
        write16(header + 6, next);
        return (XtrShapeTick){.action = XTR_SHAPE_WAIT, .carry = !remaining};
    }
    const uint16_t frame = read16(header + 2);
    const uint16_t advanced = (uint16_t)(frame + 1u);
    const bool wrap = signed_word(advanced) >= signed_word(read16(header));
    const uint16_t selected = wrap ? 0 : advanced;
    write16(header + 6, read16(header + 4));
    write16(header + 2, selected);
    return (XtrShapeTick){selected, wrap ? XTR_SHAPE_WRAP : XTR_SHAPE_ADVANCE, frame == UINT16_MAX};
}
