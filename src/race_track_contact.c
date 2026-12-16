#include "race_track_contact.h"
#include "race_motion.h"
#include "race_ram.h"
#include "race_random.h"

enum {
    COURSE_OBJECTS = 0x902352, COURSE_LAST = 0x9047e8, GAME_RNG = 0x91cd88,
    GLOBAL_CUE = 0x9202b0, COURSE_SPRITE = 8, COURSE_X = 2, COURSE_Z = 4, COURSE_HEIGHT = 6,
    OBJECT_X = 0, OBJECT_Z = 8, OBJECT_HEIGHT = 0x10, OBJECT_TYPE = 0x18, OBJECT_ART = 0x1a,
    OBJECT_UNDERSIDE = 0x14, OBJECT_SOLID = 0x16, COURSE_VALUE = 0xc,
    CAR_DRIVER = 2, CAR_ITEM = 0x2c, CAR_REBOUND_TIMER = 0x3c, CAR_CASH = 0xa6, CAR_ROUTE_TIMER = 0xc8,
    CAR_MODE = 4, CAR_MODE_CLOCK = 6, CAR_VERTICAL_SPEED = 8, CAR_VERTICAL_PHASE = 0xa,
    CAR_HEADING_FINE = 0x56, CAR_HEADING = 0x5a, CAR_SPEED = 0x64, CAR_DRIFT = 0x66,
    CAR_DRIFT_HEADING = 0x68, CAR_SPIN = 0x6a, CAR_X = 0x6c, CAR_Z = 0x70, CAR_HEIGHT = 0x78, CAR_WIDTH = 0x7c,
    CAR_CLEARANCE = 0x80, CAR_CUE = 0xb4, CAR_DAMAGE = 0xb5,
    ANGLE_FINE_TURN = 0xb4000, ANGLE_TURN = 0x2d0, RACE_RANDOM_PARITY = 0x8e14b9,
    CARRY = 1, OVERFLOW = 2, ZERO = 4, NEGATIVE = 8, EXTEND = 16,
};

static uint16_t word(const uint8_t *p)
{
    return xtr_read_be16(p);
}

static uint32_t longword(const uint8_t *p)
{
    return xtr_read_be32(p);
}

static void set_word(uint8_t *p, uint16_t value)
{
    xtr_write_be16(p, value);
}

static void set_long(uint8_t *p, uint32_t value)
{
    xtr_write_be32(p, value);
}

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return xtr_ram_span(memory, address, bytes);
}

static int32_t signed_word(uint16_t v)
{
    return v & 0x8000u ? (int32_t)v - 0x10000 : v;
}

static uint16_t shift_signed_word(uint16_t v, unsigned bits)
{
    return (uint16_t)((v >> bits) | (v & 0x8000u ? 0xffffu << (16 - bits) : 0));
}

static void set_low(uint32_t *out, uint16_t v)
{
    *out = (*out & 0xffff0000u) | v;
}

static void test_value(XtrTrackContact *scan, uint32_t v, uint32_t sign)
{
    scan->condition = (uint8_t)((scan->condition & EXTEND) | (!v ? ZERO : 0) | (v & sign ? NEGATIVE : 0));
}

static uint16_t add_word(XtrTrackContact *scan, uint16_t a, uint16_t b)
{
    const uint32_t sum = (uint32_t)a + b;
    const uint16_t v = (uint16_t)sum;
    scan->condition = sum > 0xffffu ? EXTEND : 0;
    test_value(scan, v, 0x8000);
    if (sum > 0xffffu) scan->condition |= CARRY;
    if ((a ^ v) & ~(a ^ b) & 0x8000u) scan->condition |= OVERFLOW;
    return v;
}

static uint16_t subtract_word(XtrTrackContact *scan, uint16_t a, uint16_t b, bool compare)
{
    const uint16_t v = (uint16_t)(a - b);
    const unsigned x = compare ? scan->condition & EXTEND : a < b ? EXTEND : 0;
    scan->condition = (uint8_t)(x | (a < b ? CARRY : 0));
    if (!v) scan->condition |= ZERO;
    if (v & 0x8000u) scan->condition |= NEGATIVE;
    if ((a ^ v) & (a ^ b) & 0x8000u) scan->condition |= OVERFLOW;
    return v;
}

static uint16_t absolute_gap(uint16_t gap)
{
    return gap & 0x8000u ? (uint16_t)(0u - gap) : gap;
}

static uint16_t axis_distance(XtrTrackContact *scan, uint16_t origin, uint16_t probe)
{
    const uint16_t delta = (uint16_t)(origin - probe);
    const uint16_t gap = absolute_gap(delta);
    /* The final compare overwrites the subtraction flags except X.
       Negating a negative word always sets X, including -32768. */
    scan->condition = (delta & 0x8000u) || origin < probe ? EXTEND : 0;
    set_low(&scan->distance, gap);
    subtract_word(scan, gap, (uint16_t)scan->axis_limit, true);
    return gap;
}

/* A shallow contact with the top of a solid prop nudges both headings
 * without replacing the driver's proposed position. It consumes two draws. */
static void glance_over_prop(XtrEffectMemory memory, uint8_t *car, XtrTrackContact *scan, uint32_t x)
{
    set_word(car + CAR_VERTICAL_SPEED, 500);
    car[CAR_CUE] = 5;
    const uint16_t speed = word(car + CAR_SPEED);
    int32_t boost = signed_word(shift_signed_word(speed, 4));
    if (speed & 0x8000u) {
        if (boost > -640) boost = -640;
    } else if (boost < 640) {
        boost = 640;
    }
    set_word(car + CAR_SPEED, (uint16_t)(speed + boost));
    const uint16_t drift = word(car + CAR_DRIFT);
    set_word(car + CAR_DRIFT, (uint16_t)(drift + shift_signed_word(drift, 4)));

    uint8_t *random = span(memory, GAME_RNG, 4);
    uint32_t seed = longword(random);
    uint32_t heading = longword(car + CAR_HEADING_FINE) - (uint32_t)xtr_race_random(&seed, 20) * 1024u;
    if (heading & 0x80000000u) heading += ANGLE_FINE_TURN;
    set_long(car + CAR_HEADING_FINE, heading);
    heading >>= 8;
    const uint16_t coarse = (uint16_t)heading >> 2;
    set_word(car + CAR_HEADING, coarse);

    const uint16_t turn = xtr_race_random(&seed, 20);
    set_long(random, seed);
    uint16_t drift_heading = subtract_word(scan, word(car + CAR_DRIFT_HEADING), turn, false);
    if (drift_heading & 0x8000u) drift_heading = add_word(scan, drift_heading, ANGLE_TURN);
    set_word(car + CAR_DRIFT_HEADING, drift_heading);

    /* The original RNG saves/restores these two scratch registers as words. */
    scan->axis_limit = (uint32_t)signed_word((uint16_t)scan->axis_limit);
    scan->distance = (uint32_t)signed_word(coarse);
    scan->radius_squared = x;
    test_value(scan, x, 0x80000000u);
    ++scan->glances;
}

static void crash_under_prop(XtrEffectMemory memory, uint8_t *car, XtrTrackContact *scan)
{
    set_word(car + CAR_MODE, 20);
    set_word(car + CAR_MODE_CLOCK, 0);
    set_word(car + CAR_VERTICAL_SPEED, 2);
    set_word(car + CAR_VERTICAL_PHASE, 0);
    set_word(car + CAR_HEIGHT, 0);
    set_word(car + CAR_SPEED, 0);
    set_word(car + CAR_DRIFT, 0);
    set_word(car + CAR_SPIN, 0);
    car[CAR_CUE] = 4;
    *span(memory, GLOBAL_CUE, 1) = 4;
    test_value(scan, 4, 0x80);
    if (!(car[CAR_DAMAGE] & 1u)) scan->condition |= ZERO;
    car[CAR_DAMAGE] |= 1;
    scan->art = memory.vectors;
}

static XtrTrackContactResult check_prop_height(XtrEffectMemory memory, uint8_t *car, XtrTrackContact *scan,
                                               const uint8_t *object, const uint8_t *def,
                                               uint32_t frame, uint16_t frame_index, uint32_t x)
{
    const uint16_t type = word(def + OBJECT_TYPE);
    subtract_word(scan, type, 3, true);
    if (type == 3) return XTR_TRACK_NO_CONTACT;

    const uint16_t raw_height = word(def + OBJECT_HEIGHT);
    const uint16_t height = raw_height & 0x8000u ? 0 : (uint16_t)(raw_height >> 5);
    if (raw_height & 0x8000u) scan->radius_squared = 0;
    set_low(&scan->radius_squared, height);
    const uint16_t top = (uint16_t)(word(object + COURSE_HEIGHT) + height);
    const uint16_t rise = subtract_word(scan, top, word(car + CAR_HEIGHT), false);
    set_low(&scan->distance, rise);
    if (!rise) return XTR_TRACK_OBJECT_CONTACT;

    if (rise & 0x8000u) {
        set_low(&scan->radius_squared, frame_index);
        const uint16_t extent = word(span(memory, frame + 10, 2));
        const uint16_t clearance = add_word(scan, (uint16_t)(0u - rise - extent), 2);
        set_low(&scan->distance, clearance);
        if (!(clearance & 0x8000u)) return XTR_TRACK_NO_CONTACT;
        test_value(scan, type, 0x8000);
        if (type) return XTR_TRACK_OBJECT_CONTACT;
        const uint16_t top_gap = add_word(scan, clearance, 10);
        set_low(&scan->distance, top_gap);
        if (top_gap & 0x8000u) return XTR_TRACK_OBJECT_CONTACT;
        glance_over_prop(memory, car, scan, x);
        return XTR_TRACK_NO_CONTACT;
    }

    const uint16_t clearance = add_word(scan, (uint16_t)(rise - word(car + CAR_CLEARANCE)), 0xfffa);
    set_low(&scan->distance, clearance);
    if (!(clearance & 0x8000u)) return XTR_TRACK_NO_CONTACT;
    test_value(scan, type, 0x8000);
    if (type) return XTR_TRACK_OBJECT_CONTACT;
    const uint16_t solid = word(def + OBJECT_SOLID);
    test_value(scan, solid, 0x8000);
    if (!solid) return XTR_TRACK_OBJECT_CONTACT;
    const uint16_t underside = word(def + OBJECT_UNDERSIDE);
    test_value(scan, underside, 0x8000);
    if (!(underside & 0x8000u)) return XTR_TRACK_OBJECT_CONTACT;
    crash_under_prop(memory, car, scan);
    return XTR_TRACK_UNDERSIDE_CRASH;
}

static XtrTrackContactResult check_prop(XtrEffectMemory memory, uint8_t *car, XtrTrackContact *scan,
                                      const uint8_t *object, const uint8_t *def, uint16_t dx, uint32_t x)
{
    scan->distance = (uint32_t)dx * dx;
    scan->x_squared = (uint32_t)signed_word((uint16_t)scan->distance);

    const uint16_t offset_z = shift_signed_word(word(def + OBJECT_Z), 7);
    set_low(&scan->radius_squared, offset_z);
    const uint16_t origin_z = (uint16_t)(word(object + COURSE_Z) + offset_z);
    const uint16_t dz = axis_distance(scan, origin_z, (uint16_t)scan->probe_z);
    if (signed_word(dz) > signed_word((uint16_t)scan->axis_limit)) return XTR_TRACK_NO_CONTACT;

    scan->art = longword(def + OBJECT_ART);
    const uint16_t frame_index = word(span(memory, scan->art + 2, 2));
    const uint32_t frame = scan->art + (uint32_t)(signed_word(frame_index) * 8);
    const uint16_t size = word(span(memory, frame + 8, 2));
    const uint16_t radius = (uint16_t)((size >> 1) - 1u + scan->reach);
    scan->radius_squared = (uint32_t)radius * radius;
    scan->distance = (uint32_t)dz * dz;
    const uint16_t distance = add_word(scan, (uint16_t)scan->distance, (uint16_t)scan->x_squared);
    set_low(&scan->distance, distance);
    subtract_word(scan, distance, (uint16_t)scan->radius_squared, true);
    if (signed_word(distance) >= signed_word((uint16_t)scan->radius_squared)) return XTR_TRACK_NO_CONTACT;
    return check_prop_height(memory, car, scan, object, def, frame, frame_index, x);
}

XtrTrackContactResult xtr_scan_track_contact(XtrEffectMemory memory, uint32_t driver,
                                             uint32_t x, uint32_t z, XtrTrackScanEntry entry,
                                             XtrTrackContact *scan)
{
    uint8_t *car = span(memory, driver, CAR_DAMAGE + 1);
    if (entry == XTR_TRACK_SCAN_START) {
        scan->probe_x = (x << 16) | (x >> 17);
        scan->probe_z = (z << 16) | (z >> 17);
        scan->reach = word(car + CAR_WIDTH) >> 1;
        set_low(&scan->axis_limit, add_word(scan, (uint16_t)scan->reach, 61));
        scan->object = longword(span(memory, COURSE_OBJECTS, 4));
        scan->remaining = word(span(memory, COURSE_LAST, 2));
        test_value(scan, scan->remaining, 0x8000);
        if (scan->remaining & 0x8000u) return XTR_TRACK_NO_CONTACT;
    } else {
        scan->object += XTR_EFFECT_OBJECT_BYTES;
        if (--scan->remaining == UINT16_MAX) return XTR_TRACK_NO_CONTACT;
    }

    const uint16_t probe_x = (uint16_t)scan->probe_x;
    /* Prototype X offsets are signed words shifted right by seven.
       Fold the distance at $8000 because the original also accepts an
       absolute gap of $8000 as a negative word. Keep the final prop on
       the exact path to publish its scratch words and flags. */
    const unsigned radius = (uint16_t)scan->axis_limit + 256u;
    const unsigned near_start = (unsigned)probe_x - radius;
    for (;;) {
        const uint8_t *object = span(memory, scan->object, XTR_EFFECT_OBJECT_BYTES);
        const uint16_t object_x = word(object + COURSE_X);
        if (!object_x) {
            /* Removed objects create holes without consuming the active count. */
            scan->object += XTR_EFFECT_OBJECT_BYTES;
            continue;
        }
        if ((((unsigned)object_x - near_start) & 0x7fffu) > 2u * radius && scan->remaining) {
            --scan->remaining;
            scan->object += XTR_EFFECT_OBJECT_BYTES;
            continue;
        }

        const uint32_t definition = longword(object + COURSE_SPRITE);
        const uint8_t *def = span(memory, definition, OBJECT_ART + 4);
        const uint16_t offset_x = shift_signed_word(word(def + OBJECT_X), 7);
        const uint16_t origin_x = (uint16_t)(object_x + offset_x);
        const uint16_t dx = absolute_gap((uint16_t)(origin_x - probe_x));
        if (signed_word(dx) <= signed_word((uint16_t)scan->axis_limit)) {
            scan->definition = definition;
            const XtrTrackContactResult result = check_prop(memory, car, scan, object, def, dx, x);
            if (result != XTR_TRACK_NO_CONTACT) return result;
        } else if (!scan->remaining) {
            /* Following active props overwrite these scratch words and
               flags. Publish a horizontal rejection only at list end. */
            scan->definition = definition;
            set_low(&scan->radius_squared, offset_x);
            axis_distance(scan, origin_x, probe_x);
        }
        scan->object += XTR_EFFECT_OBJECT_BYTES;
        if (--scan->remaining == UINT16_MAX) return XTR_TRACK_NO_CONTACT;
    }
}

XtrTrackResponse xtr_track_response(XtrEffectMemory memory, uint32_t object, uint32_t definition, uint32_t car)
{
    XtrTrackResponse response = {.value = word(span(memory, object + COURSE_VALUE, 2))};
    if (signed_word(response.value) > 0) {
        response.kind = XTR_TRACK_VALUE;
    } else {
        response.type = word(span(memory, definition + OBJECT_TYPE, 2));
        response.kind = !response.type ? XTR_TRACK_SOLID :
                         response.type & 0x8000u ? XTR_TRACK_FADE :
                         response.type == 4 ? XTR_TRACK_SPIN : XTR_TRACK_PUSH;
    }
    if (response.kind == XTR_TRACK_VALUE || response.kind == XTR_TRACK_PUSH)
        response.driver = word(span(memory, car + CAR_DRIVER, 2));
    return response;
}

void xtr_collect_track_value(XtrEffectMemory memory, uint32_t driver, uint16_t value)
{
    uint8_t *car = span(memory, driver, CAR_CUE + 1);
    set_long(car + CAR_CASH, longword(car + CAR_CASH) + value);
    car[CAR_CUE] = 7;
}

bool xtr_spin_from_track_hit(XtrEffectMemory memory, uint32_t driver)
{
    uint8_t *car = span(memory, driver, CAR_CUE + 1);
    car[CAR_CUE] = 3;
    *span(memory, GLOBAL_CUE, 1) = 3;
    if (word(car + CAR_ITEM) == 0xfffb) return false;

    uint8_t *random = span(memory, GAME_RNG, 4);
    uint32_t seed = longword(random);
    const uint32_t angle = (uint32_t)xtr_race_random(&seed, 480) * 32u + 0xb400u;
    set_long(random, seed);
    set_word(car + CAR_MODE, 11);
    set_long(car + CAR_MODE_CLOCK, angle);
    set_word(car + CAR_VERTICAL_PHASE, *span(memory, RACE_RANDOM_PARITY, 1) & 1u ? 1 : 0xffff);
    return true;
}

static XtrRaceDirection read_heading(XtrEffectMemory memory, uint16_t heading)
{
    const uint32_t address = memory.vectors + (uint32_t)(signed_word(heading) * 2);
    return (XtrRaceDirection){word(span(memory, address, 2)), word(span(memory, address + 0x168, 2))};
}

XtrTrackRebound xtr_rebound_from_track(XtrEffectMemory memory, uint32_t driver)
{
    uint8_t *car = span(memory, driver, CAR_ROUTE_TIMER + 2);
    const uint16_t speed = (uint16_t)(0u - shift_signed_word(word(car + CAR_SPEED), 2));
    const uint32_t timer = signed_word(speed) > 0 ? 0x7fff0000u : 0;
    int32_t drift = -signed_word(shift_signed_word(word(car + CAR_DRIFT), 2));
    if (drift < 0) {
        if (drift > -512) drift = -512;
    } else if (drift < 512) {
        drift = 512;
    }
    set_word(car + CAR_ROUTE_TIMER, (uint16_t)(word(car + CAR_ROUTE_TIMER) - 3u));
    set_long(car + CAR_REBOUND_TIMER, timer);
    car[CAR_CUE] = 3;
    set_word(car + CAR_SPEED, speed);
    set_word(car + CAR_DRIFT, (uint16_t)drift);

    const uint16_t heading = word(car + CAR_DRIFT_HEADING);
    const XtrRacePosition origin = {longword(car + CAR_X), longword(car + CAR_Z)};
    const XtrRaceDirection forward = read_heading(memory, word(car + CAR_HEADING));
    const XtrRaceDirection recoil = read_heading(memory, heading);
    const XtrRaceMotion motion = xtr_race_retry_motion(origin, forward, recoil, speed, (uint16_t)drift);
    const XtrRacePosition last = motion.vector;
    return (XtrTrackRebound){.x = motion.position.x, .z = motion.position.z,
        .final_x = last.x, .final_z = last.z, .final_z_origin = motion.position.z + last.z, .timer = timer,
        .speed_step = shift_signed_word(speed, 6), .drift_step = shift_signed_word((uint16_t)drift, 6),
        .heading = heading};
}
