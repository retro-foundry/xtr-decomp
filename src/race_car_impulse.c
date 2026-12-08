#include "race_car_impulse.h"

static int signed_word(uint16_t word)
{
    return word & 0x8000u ? (int)word - 0x10000 : word;
}

static int floor_shift(int value, unsigned bits)
{
    const int scale = 1 << bits;
    return value < 0 ? -((-value + scale - 1) / scale) : value / scale;
}

uint16_t xtr_car_relative_heading(uint16_t self, uint16_t other)
{
    const uint16_t offset = (uint16_t)(self - (unsigned)other);
    return (uint16_t)(offset & 0x8000u ? offset + 720u : offset);
}

static void push(XtrImpactChange *target, XtrImpactCar source, XtrImpactCar receiver)
{
    int impulse = floor_shift(signed_word(source.speed), 1);
    target->residual_heading = source.heading;
    if (impulse > -448 && impulse < 448) {
        impulse = -floor_shift(signed_word(receiver.speed), 1);
        target->residual_heading = receiver.heading;
    }
    if (impulse < 0 && impulse > -640) impulse = -640;
    if (impulse >= 0 && impulse < 640) impulse = 640;
    target->residual = (uint16_t)impulse;
}

/* The equal-height response first installs the two residual pushes.
 * Forward speed separately transfers along the original cosine table.
 * Each side uses the other's pre-impact speed, not an updated value. */
XtrCarImpact xtr_car_impact(XtrImpactCar self, XtrImpactCar other, uint16_t cosine)
{
    XtrCarImpact result = {0};
    push(&result.self, other, self);
    push(&result.other, self, other);
    const int cos_signed = signed_word(cosine);
    const int magnitude = cos_signed < 0 ? signed_word((uint16_t)-cos_signed) : cos_signed;
    const int self_speed = signed_word(self.speed), other_speed = signed_word(other.speed);
    const int own_transfer = floor_shift(self_speed * magnitude, 14);
    const int other_transfer = floor_shift(other_speed * magnitude, 14);
    const int own_half = floor_shift(signed_word((uint16_t)(self_speed - own_transfer)), 1);
    const int other_half = floor_shift(signed_word((uint16_t)(other_speed - other_transfer)), 1);
    result.self.braked_half = (uint16_t)own_half;
    result.other.braked_half = (uint16_t)other_half;
    result.self.speed = (uint16_t)(own_half + (cos_signed < 0 ? -other_transfer : other_transfer));
    result.other.speed = (uint16_t)(other_half + (cos_signed < 0 ? -own_transfer : own_transfer));
    result.self.contact_counter = (uint16_t)(self.contact_counter - 2u);
    result.other.contact_counter = (uint16_t)(other.contact_counter - 2u);
    return result;
}
