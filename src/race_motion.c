#include "race_motion.h"

static int signed_word(uint16_t word)
{
    return word & 0x8000u ? (int)word - 0x10000 : word;
}

static int step_speed(uint16_t speed)
{
    const int v = signed_word(speed);
    return v >= 0 ? v / 64 : -((-v + 63) / 64); /* ASR.W for reverse. */
}

static uint16_t damp_residual(uint16_t residual)
{
    const int signed_residual = signed_word(residual);
    const unsigned magnitude = signed_residual < 0 ? (unsigned)-signed_residual : (unsigned)signed_residual;
    const unsigned reduced = magnitude * 1000u / 1024u;
    return (uint16_t)(signed_residual < 0 ? 0u - reduced : reduced);
}

static XtrRacePosition scale_vector(XtrRaceDirection direction, int speed)
{
    /* The direction table uses z pointing away from the race coordinates. */
    return (XtrRacePosition){(uint32_t)(signed_word(direction.sine) * speed),
                             (uint32_t)(signed_word(direction.cosine) * speed)};
}

static void add_motion(XtrRaceMotion *motion, XtrRaceDirection direction, int step)
{
    motion->last_step = (uint16_t)step;
    motion->vector = scale_vector(direction, step);
    motion->position.x += motion->vector.x;
    motion->z_carry = motion->position.z < motion->vector.z;
    motion->position.z -= motion->vector.z;
}

XtrRaceMotion xtr_race_motion(XtrRacePosition origin,
                              XtrRaceDirection travel, XtrRaceDirection recoil,
                              uint16_t speed, uint16_t residual)
{
    /* As on the original path, a nonzero residual still reads and uses
     * its direction when damping reduces its magnitude to zero. */
    XtrRaceMotion motion = {.position = origin, .residual = damp_residual(residual)};
    add_motion(&motion, travel, step_speed(speed));
    if (residual)
        add_motion(&motion, recoil, step_speed(motion.residual));
    return motion;
}

XtrRaceMotion xtr_race_retry_motion(XtrRacePosition origin,
                                    XtrRaceDirection travel, XtrRaceDirection recoil,
                                    uint16_t speed, uint16_t residual)
{
    XtrRaceMotion motion = {.position = origin, .residual = residual};
    add_motion(&motion, travel, step_speed(speed));
    if (residual)
        add_motion(&motion, recoil, step_speed(residual));
    return motion;
}

XtrRaceMotion xtr_race_rear_point(XtrRacePosition origin, XtrRaceDirection body)
{
    XtrRaceMotion motion = {.vector = scale_vector(body, 664)};
    motion.position.x = origin.x - motion.vector.x;
    motion.position.z = origin.z + motion.vector.z;
    motion.z_carry = motion.position.z < origin.z;
    return motion;
}
