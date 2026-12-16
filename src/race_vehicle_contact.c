#include "race_vehicle_contact.h"
#include "race_car_contact.h"
#include "race_car_impulse.h"
#include "race_car_motion.h"
#include "race_projectile_pool.h"
#include "race_ram.h"
#include "race_wall.h"

enum {
    CAR_ROSTER = 0x8e16da, CAR_COUNT = 0x8e1422, PENDING_CELLS = 0x8e1524,
    WALL_GRID = 0x8e1faa, WALL_RECORDS = 0x8e1fb2, VECTORS = 0x8e2d7c, COS_OFFSET = 0x168,
    CRASH_CUE = 0x9202b0, PEER_LIST_COMPLETE = 0x9141ae, WRECK = 0x91505e, WRONG_WAY = 0x916ef6,
    CREDIT_PEER = 0x913e20, CREDIT_SELF = 0x913f36, DRAW_RANDOM = 0x91cd50,
};

static void low_word(uint32_t *d, uint16_t value) { *d = (*d & 0xffff0000u) | value; }
static void low_byte(uint32_t *d, uint8_t value) { *d = (*d & 0xffffff00u) | value; }

static void logic(XtrCallbackState *f, uint32_t value, unsigned bits)
{
    xtr_callback_keep_x(f, xtr_word_test(value, bits).flags);
}

static void compare_byte(XtrCallbackState *f, uint16_t left, uint8_t right)
{
    xtr_callback_keep_x(f, xtr_word_sum(left, right, 8, true).flags);
}

static void push(XtrEffectMemory m, XtrCallbackState *f, uint32_t value)
{
    f->a[7] -= 4;
    xtr_ram_write32(m, f->a[7], value);
}

static uint32_t pop(XtrEffectMemory m, XtrCallbackState *f)
{
    const uint32_t value = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
    return value;
}

static XtrRacePosition position(XtrEffectMemory m, uint32_t car)
{
    return (XtrRacePosition){xtr_ram_read32(m, car + 0x6c), xtr_ram_read32(m, car + 0x70)};
}

static XtrRaceDirection direction(XtrEffectMemory m, uint32_t table, uint16_t heading)
{
    const uint32_t index = 2u * xtr_ram_word_index(heading);
    return (XtrRaceDirection){xtr_ram_read16(m, table + index), xtr_ram_read16(m, table + COS_OFFSET + index)};
}

static void publish_motion(XtrCallbackState *f, XtrRaceMotion move)
{
    f->d[0] = move.position.x;
    f->d[1] = move.position.z;
    f->d[2] = move.vector.z;
    f->d[3] = move.vector.x;
    f->x = move.z_carry;
}

static void propose(XtrEffectMemory m, XtrCallbackState *f)
{
    const uint32_t car = f->a[4];
    const uint16_t speed = (uint16_t)f->d[4], residual = xtr_ram_read16(m, car + 0x66);
    const uint16_t rear_heading = residual ? xtr_ram_read16(m, car + 0x68) : 0;
    const XtrRaceDirection travel = direction(m, VECTORS, (uint16_t)f->d[5]);
    const XtrRaceDirection recoil = residual ? direction(m, VECTORS, rear_heading) : (XtrRaceDirection){0};
    const XtrRaceMotion move = xtr_race_motion((XtrRacePosition){f->d[0], f->d[1]}, travel, recoil, speed, residual);
    xtr_ram_write16(m, car + 0x64, speed);
    if (residual) {
        xtr_ram_write16(m, car + 0x66, move.residual);
        f->d[4] = move.last_step; /* The original multiply cleared the upper word. */
        low_word(&f->d[5], rear_heading);
    } else {
        low_word(&f->d[4], 0);
    }
    f->a[0] = VECTORS;
    publish_motion(f, move);
    f->pc = XTR_VEHICLE_CONTACT;
}

static void accept(XtrEffectMemory m, XtrCallbackState *f)
{
    const uint32_t car = f->a[4];
    const XtrRacePosition accepted = {f->d[0], f->d[1]};
    const uint16_t heading = xtr_ram_read16(m, car + 0x8a);
    const XtrRaceMotion rear = xtr_race_rear_point(accepted, direction(m, f->a[0], heading));
    xtr_ram_write32(m, car + 0x6c, accepted.x);
    xtr_ram_write32(m, car + 0x70, accepted.z);
    xtr_ram_write32(m, car + 0x8e, rear.position.x);
    xtr_ram_write32(m, car + 0x92, rear.position.z);
    publish_motion(f, rear);
    low_word(&f->d[5], heading);
    logic(f, rear.position.z, 32);
    f->pc = WRONG_WAY;
}

static void quiet(XtrEffectMemory m, XtrCallbackState *f)
{
    xtr_set_quiet_wreck_mode(m, f->a[4]);
    logic(f, 0, 32);
}

static void choose_contact(XtrEffectMemory m, XtrCallbackState *f)
{
    const uint16_t ticks = xtr_car_contact_window(m, f->a[4]);
    logic(f, ticks, 16);
    if (!ticks) {
        quiet(m, f);
        f->pc = XTR_VEHICLE_ACCEPT;
    } else {
        f->a[6] = 0;
        push(m, f, XTR_VEHICLE_ACCEPT);
        f->pc = XTR_VEHICLE_SWEEP;
    }
}

static void begin_sweep(XtrEffectMemory m, XtrCallbackState *f)
{
    const XtrRacePosition proposed = {f->d[0], f->d[1]};
    const XtrWallSweep sweep = xtr_wall_sweep(xtr_ram_read32(m, WALL_GRID), proposed, position(m, f->a[4]));
    push(m, f, proposed.z);
    push(m, f, proposed.x);
    low_word(&f->d[2], sweep.proposed.x);
    low_word(&f->d[3], sweep.proposed.z);
    low_word(&f->d[4], sweep.previous.x);
    low_word(&f->d[5], sweep.previous.z);
    f->a[1] = PENDING_CELLS;
    f->a[2] = sweep.first_cell;
    f->a[3] = xtr_ram_read32(m, WALL_RECORDS);
    for (unsigned i = 0; i < sweep.pending_words; ++i)
        xtr_ram_write32(m, PENDING_CELLS + 4u * i, sweep.pending[i]);
    f->pc = XTR_WALL_NEXT;
}

static void next_wall(XtrEffectMemory m, XtrCallbackState *f)
{
    const uint8_t id = xtr_ram_read8(m, f->a[2]);
    ++f->a[2];
    if (id == 0xff) {
        /* End of a cell's list. Zero ends the pending-cell list. */
        f->a[2] = xtr_ram_read32(m, f->a[1]);
        f->a[1] += 4;
        f->pc = f->a[2] ? XTR_WALL_NEXT : XTR_WALL_END;
        return;
    }
    f->d[0] = 2u * id;
    f->a[5] = f->a[3] + 16u * id;
    logic(f, f->d[0], 16);
    f->x = 0;
    f->pc = XTR_WALL_TEST;
}

static void test_wall(XtrEffectMemory m, XtrCallbackState *f, XtrVehicleContactStats *trace)
{
    const uint32_t wall = f->a[5];
    const XtrWall segment = {
        {xtr_ram_read16(m, wall), xtr_ram_read16(m, wall + 2)},
        {xtr_ram_read16(m, wall + 4), xtr_ram_read16(m, wall + 6)},
        xtr_ram_read16(m, wall + 0x0a), xtr_ram_read16(m, wall + 0x0c),
    };
    const XtrWallContact hit = xtr_wall_contact((XtrWallPoint){(uint16_t)f->d[2], (uint16_t)f->d[3]},
                                               (XtrWallPoint){(uint16_t)f->d[4], (uint16_t)f->d[5]}, segment);
    if (!hit.hit) {
        f->pc = XTR_WALL_NEXT;
        return;
    }
    if (trace && !xtr_ram_read8(m, wall + 0x0e)) ++trace->wall_contacts;
    f->d[0] = hit.wall_fraction;
    f->d[1] = hit.denominator;
    f->d[6] = hit.wall_fraction_product;
    low_word(&f->d[7], hit.x_from_wall);
    f->x = hit.extend;
    f->pc = XTR_WALL_HIT;
}

static void follow_wall_gate(XtrEffectMemory m, XtrCallbackState *f, uint32_t wall, uint32_t car, uint8_t first)
{
    const uint16_t checkpoint = xtr_ram_read16(m, car + 0xae);
    const uint8_t end = xtr_ram_read8(m, wall + 0x0f);
    const XtrWallGate gate = xtr_wall_gate((uint8_t)checkpoint, first, end);
    low_word(&f->d[6], checkpoint);
    compare_byte(f, checkpoint, first);
    if (gate != XTR_WALL_GATE_BEFORE) {
        low_byte(&f->d[1], end);
        compare_byte(f, checkpoint, end);
        if (gate == XTR_WALL_GATE_ADVANCE) {
            xtr_ram_write8(m, car + 0xaf, end);
            logic(f, end, 8);
        }
    }
    f->pc = XTR_WALL_NEXT;
}

static void respond_to_wall(const XtrVehicleContact *v)
{
    const XtrEffectMemory m = v->memory;
    XtrCallbackState *const f = v->frame;
    const uint32_t wall = f->a[5], car = f->a[4];
    const uint8_t first = xtr_ram_read8(m, wall + 0x0e);
    low_byte(&f->d[0], first);
    logic(f, first, 8);
    if (first) {
        follow_wall_gate(m, f, wall, car, first);
        return;
    }

    f->a[7] += 8; /* Discard proposed X/Z while keeping the caller continuation. */
    const XtrWallResponse response = xtr_wall_response(f->a[6]);
    if (response != XTR_WALL_REBOUND) {
        if (v->trace) ++v->trace->wall_stops;
        if (response == XTR_WALL_RESET) v->call(m.context, XTR_VEHICLE_QUIET);
        f->pc = XTR_VEHICLE_RESTORE;
        return;
    }

    if (v->trace) ++v->trace->wall_rebounds;
    const XtrWallRebound rebound = xtr_wall_rebound(xtr_ram_read16(m, car + 0x64), xtr_ram_read16(m, car + 0xc8));
    const uint16_t heading = xtr_ram_read16(m, car + 0x5a), normal = xtr_ram_read16(m, wall + 8);
    const XtrRaceMotion move = xtr_race_retry_motion(position(m, car), direction(m, f->a[0], heading),
                                                     direction(m, f->a[0], normal), rebound.speed, rebound.residual);
    xtr_ram_write16(m, car + 0xc8, rebound.contact_counter);
    xtr_ram_write16(m, car + 0x64, rebound.speed);
    xtr_ram_write16(m, car + 0x66, rebound.residual);
    xtr_ram_write16(m, car + 0x68, normal);
    xtr_ram_write8(m, car + 0xb4, 3);
    f->a[6] = UINT32_C(0xfffffffe);
    publish_motion(f, move);
    low_word(&f->d[4], rebound.residual ? move.last_step : 0);
    low_word(&f->d[5], rebound.residual ? normal : heading);
    f->pc = XTR_VEHICLE_SWEEP;
}

static void finish_sweep(XtrEffectMemory m, XtrCallbackState *f)
{
    f->d[0] = pop(m, f);
    f->d[1] = pop(m, f);
    low_word(&f->d[4], (uint16_t)(xtr_ram_read16(m, f->a[4] + 0x7c) >> 1));
    f->a[1] = CAR_ROSTER;
    const XtrWordResult last = xtr_word_sum(xtr_ram_read16(m, CAR_COUNT), 1, 16, true);
    low_word(&f->d[7], (uint16_t)last.value);
    xtr_callback_arithmetic(f, last.flags);
    f->pc = XTR_PEER_TEST;
}

static void test_peer(XtrEffectMemory m, XtrCallbackState *f, XtrVehicleContactStats *trace)
{
    const uint32_t car = f->a[4], peer = f->a[1];
    f->pc = XTR_PEER_NEXT;
    if (car == peer) return;
    const uint8_t *record = xtr_ram_span(m, peer + 0x6c, 0x12);
    const XtrRacePosition peer_position = {xtr_read_be32(record), xtr_read_be32(record + 4)};
    const XtrCarContact hit = xtr_car_contact((XtrRacePosition){f->d[0], f->d[1]}, peer_position,
                                             (uint16_t)f->d[4], xtr_read_be16(record + 0x10));
    if (!hit.overlap) return;
    f->d[5] = hit.distance_squared;
    f->d[2] = hit.z_squared;
    f->d[3] = hit.radius_squared;
    const XtrCarHeightContact height = xtr_car_height_contact(
        xtr_ram_read16(m, car + 0x78), xtr_ram_read16(m, car + 0x80), xtr_ram_read16(m, peer + 0x78),
        xtr_ram_read16(m, peer + 4), xtr_ram_read16(m, peer + 8), hit.extend);
    if (height.changed_difference) low_word(&f->d[2], height.difference);
    f->x = height.extend;
    if (trace && height.action != XTR_CARS_PASS) ++trace->car_contacts;
    switch (height.action) {
    case XTR_CARS_PASS: break;
    case XTR_CARS_SAME_LEVEL: f->pc = XTR_PEER_LEVEL; break;
    case XTR_CARS_SELF_HIGHER: f->pc = XTR_PEER_HIGHER; break;
    case XTR_CARS_HOLD_POSITION: f->pc = XTR_VEHICLE_RESTORE; break;
    case XTR_CARS_OTHER_DESCENDING: f->pc = XTR_PEER_FALLING; break;
    case XTR_CARS_OTHER_RISING: f->pc = XTR_PEER_RISING; break;
    }
}

static void next_peer(XtrCallbackState *f)
{
    const XtrCarPeer next = xtr_next_car_peer(f->a[1], (uint16_t)f->d[7]);
    f->a[1] = next.car;
    low_word(&f->d[7], next.counter);
    f->pc = next.has_peer ? XTR_PEER_TEST : PEER_LIST_COMPLETE;
}

void xtr_vehicle_scan_peers(const XtrVehicleContact *v)
{
    XtrCallbackState *const f = v->frame;
    do {
        test_peer(v->memory, f, v->trace);
        if (f->pc != XTR_PEER_NEXT) return;
        next_peer(f);
    } while (f->pc == XTR_PEER_TEST);
}

void xtr_vehicle_scan_walls(const XtrVehicleContact *v)
{
    XtrCallbackState *const f = v->frame;
    do {
        next_wall(v->memory, f);
        if (f->pc == XTR_WALL_TEST) test_wall(v->memory, f, v->trace);
    } while (f->pc == XTR_WALL_NEXT);
}

static void airborne_hit(XtrEffectMemory m, XtrCallbackState *f, XtrVehicleContactStats *trace,
                         bool self_higher, bool falling)
{
    const uint32_t lower = f->a[self_higher ? 1 : 4], upper = f->a[self_higher ? 4 : 1];
    const XtrAirImpact hit = xtr_car_air_impact(xtr_ram_read16(m, lower + 8), xtr_ram_read16(m, upper + 8),
                                               xtr_ram_read16(m, lower + 4), xtr_ram_read16(m, lower + 0x2c), falling);
    xtr_ram_write16(m, lower + 8, hit.lower_vertical);
    if (hit.response != XTR_AIR_CRASH_LOWER) {
        if (trace) {
            if (hit.response == XTR_AIR_BOUNCE) ++trace->air_bounces;
            else ++trace->air_reflections;
        }
        xtr_ram_write16(m, upper + 8, hit.upper_vertical);
        xtr_ram_write8(m, lower + 0xb4, 3);
        xtr_ram_write8(m, upper + 0xb4, 3);
        low_word(&f->d[2], hit.transferred);
        f->x = hit.extend;
        logic(f, 3, 8);
        f->pc = XTR_VEHICLE_RESTORE;
        return;
    }

    if (trace) ++trace->air_crashes;
    xtr_ram_write16(m, lower + 4, 20);
    const uint8_t stopped[] = {6, 0x78, 0x0a, 0x64, 0x66, 0x6a};
    for (unsigned i = 0; i < sizeof stopped / sizeof *stopped; ++i)
        xtr_ram_write16(m, lower + stopped[i], 0);
    xtr_ram_write8(m, upper + 0xb4, 12);
    xtr_ram_write8(m, CRASH_CUE, 12);
    xtr_ram_write8(m, lower + 0xb4, 4);
    const uint8_t stop = xtr_ram_read8(m, lower + 0xb5);
    xtr_ram_write8(m, lower + 0xb5, stop | 1u);
    logic(f, 4, 8);
    f->z = !(stop & 1u);
    f->pc = self_higher ? CREDIT_SELF : CREDIT_PEER;
}

static void test_higher_peer(XtrEffectMemory m, XtrCallbackState *f, XtrVehicleContactStats *trace)
{
    const XtrHigherCarContact hit = xtr_car_higher_contact((uint16_t)f->d[2],
                                                            xtr_ram_read16(m, f->a[1] + 0x80),
                                                            xtr_ram_read16(m, f->a[4] + 8));
    low_word(&f->d[2], hit.difference);
    f->x = hit.extend;
    if (hit.action == XTR_CARS_PASS) f->pc = XTR_PEER_NEXT;
    else if (hit.action == XTR_CARS_SAME_LEVEL) f->pc = XTR_PEER_LEVEL;
    else airborne_hit(m, f, trace, true, hit.action == XTR_CARS_OTHER_DESCENDING);
}

static void level_contact(const XtrVehicleContact *v)
{
    const XtrEffectMemory m = v->memory;
    XtrCallbackState *const f = v->frame;
    const uint32_t self = f->a[4], peer = f->a[1];
    const XtrLevelContact hit = xtr_car_level_contact(position(m, self), position(m, peer), f->a[6],
                                                     xtr_ram_read16(m, self + 0x2c), xtr_ram_read16(m, peer + 0x2c));
    f->d[2] = hit.separation;
    f->x = hit.extend;
    logic(f, hit.separation, 32);
    if (hit.action == XTR_LEVEL_CLOSE_CRASH) {
        if (v->trace) ++v->trace->close_crashes;
        f->pc = WRECK;
        return;
    }
    if (hit.action == XTR_LEVEL_HOLD) {
        f->pc = XTR_VEHICLE_RESTORE;
        return;
    }
    f->a[6] = UINT32_MAX;
    if (hit.action == XTR_LEVEL_SPIN_SELF || hit.action == XTR_LEVEL_SPIN_OTHER) {
        if (v->trace) ++v->trace->contact_spins;
        const uint32_t car = hit.action == XTR_LEVEL_SPIN_SELF ? self : peer;
        xtr_ram_write16(m, car + 4, 11);
        f->d[0] = 480;
        v->call(m.context, DRAW_RANDOM);
        f->d[0] = xtr_car_spin_start(f->d[0]);
        xtr_ram_write32(m, car + 6, f->d[0]);
        logic(f, f->d[0], 32);
        f->x = 0;
    }
    f->pc = XTR_PEER_IMPULSE;
}

static XtrImpactCar impact_car(XtrEffectMemory m, uint32_t car)
{
    return (XtrImpactCar){xtr_ram_read16(m, car + 0x64), xtr_ram_read16(m, car + 0x5a),
                         xtr_ram_read16(m, car + 0xc8)};
}

static void apply_impulse(XtrEffectMemory m, uint32_t car, XtrImpactChange change)
{
    if (!change.speed) xtr_ram_write32(m, car + 0x3c, 0);
    xtr_ram_write16(m, car + 0x64, change.speed);
    xtr_ram_write16(m, car + 0x66, change.residual);
    xtr_ram_write16(m, car + 0x68, change.residual_heading);
    xtr_ram_write16(m, car + 0xc8, change.contact_counter);
    xtr_ram_write8(m, car + 0xb4, 3);
}

static void exchange_impulse(XtrEffectMemory m, XtrCallbackState *f, XtrVehicleContactStats *trace)
{
    const XtrImpactCar a = impact_car(m, f->a[4]), b = impact_car(m, f->a[1]);
    const uint16_t relative = xtr_car_relative_heading(a.heading, b.heading);
    const uint16_t cosine = xtr_ram_read16(m, VECTORS + COS_OFFSET + 2u * xtr_ram_word_index(relative));
    const XtrCarImpact hit = xtr_car_impact(a, b, cosine);
    if (trace) ++trace->car_impacts;
    apply_impulse(m, f->a[4], hit.self);
    apply_impulse(m, f->a[1], hit.other);
    low_word(&f->d[2], hit.other.speed);
    f->d[3] = 14;
    low_word(&f->d[4], hit.self.braked_half);
    low_word(&f->d[5], hit.other.braked_half);
    low_word(&f->d[6], hit.self.residual);
    logic(f, 3, 8);
    f->x = a.contact_counter < 2;
    f->pc = XTR_VEHICLE_RESTORE;
}

void xtr_vehicle_contact_step(const XtrVehicleContact *v)
{
    const XtrEffectMemory m = v->memory;
    XtrCallbackState *const f = v->frame;
    switch (f->pc) {
    case XTR_VEHICLE_PROPOSE: propose(m, f); break;
    case XTR_VEHICLE_CONTACT: choose_contact(m, f); break;
    case XTR_VEHICLE_ACCEPT: accept(m, f); break;
    case XTR_VEHICLE_SWEEP: begin_sweep(m, f); break;
    case XTR_WALL_NEXT: next_wall(m, f); break;
    case XTR_WALL_TEST: test_wall(m, f, v->trace); break;
    case XTR_WALL_HIT: respond_to_wall(v); break;
    case XTR_WALL_END: finish_sweep(m, f); break;
    case XTR_PEER_TEST: test_peer(m, f, v->trace); break;
    case XTR_PEER_NEXT: next_peer(f); break;
    case XTR_PEER_RISING: airborne_hit(m, f, v->trace, false, false); break;
    case XTR_PEER_FALLING: airborne_hit(m, f, v->trace, false, true); break;
    case XTR_PEER_HIGHER: test_higher_peer(m, f, v->trace); break;
    case XTR_PEER_LEVEL: level_contact(v); break;
    case XTR_PEER_IMPULSE: exchange_impulse(m, f, v->trace); break;
    case XTR_VEHICLE_QUIET: quiet(m, f); f->pc = pop(m, f); break;
    case XTR_VEHICLE_RESTORE:
        f->a[0] = m.vectors;
        xtr_clear_car_collision_motion(m, f->a[4], &f->d[0], &f->d[1]);
        logic(f, 0, 32);
        f->pc = pop(m, f);
        break;
    }
}
