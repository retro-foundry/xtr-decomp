#include "race_car_recovery.h"
#include "race_projectile_pool.h"
#include "race_random.h"

enum {
    CAR_DRIVER = 2, CAR_MODE = 4, CAR_HEIGHT = 6, CAR_LIFT = 8, CAR_PHASE = 0xa, CAR_RETURN_Z = 0xe,
    CAR_RISE = 0x1c, CAR_ITEM_STATE = 0x20, CAR_ITEM_TIME = 0x22, CAR_ITEM = 0x2c,
    CAR_SURFACE = 0x34, CAR_PREVIOUS_SURFACE = 0x36, CAR_REVERSE = 0x3c, CAR_STEER = 0x52,
    CAR_RETURN_HEADING = 0x57, CAR_HEADING = 0x5d, CAR_SPEED = 0x64, CAR_X = 0x6c, CAR_Z = 0x70,
    CAR_CLEARANCE = 0x78, CAR_VIEW_HEADING = 0x8a, CAR_REAR_X = 0x8e, CAR_REAR_Z = 0x92,
    CAR_CHECKPOINT = 0xae, CAR_CUE = 0xb4, CAR_ROUTE_TIME = 0xc8, CAR_ROUTE_STATE = 0xca, CAR_CONTACT_TIME = 0xcc,
    CAR_ROSTER = 0x8e16da, CAR_STRIDE = 0xe2, DRIVER_COUNT = 0x8e1422, MAX_CARS = 8,
    RACE_FIELD = 0x8e14b6, RACE_MODE = 0x8e1540, GAME_RNG = 0x91cd88,
    ARENA_SPAWNS = 0x8e1fa2, CHECKPOINTS = 0x8e1fb6, TRACK_SPAWNS = 0x8e1fba,
    TRANSFER_TICKS = 75, DROP_HEIGHT = 0x1900, REAR_LENGTH = 664,
};

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static int32_t signed_word(uint16_t v)
{
    return v & 0x8000u ? (int32_t)v - 65536 : v;
}

static int32_t signed_long(uint32_t v)
{
    return v & UINT32_C(0x80000000) ? -1 - (int32_t)~v : (int32_t)v;
}

static uint16_t half_word(uint16_t v)
{
    return (uint16_t)((v >> 1) | (v & 0x8000u));
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(uint8_t *p, uint32_t value)
{
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

XtrRecoveryHold xtr_tick_recovery_hold(XtrEffectMemory memory, uint32_t driver, XtrRecoveryHoldMode mode)
{
    uint8_t *car = span(memory, driver, CAR_RISE + 2);
    XtrRecoveryHold hold = {0};
    if (mode == XTR_RECOVERY_RISE) {
        hold.before = word(car + CAR_RISE);
        hold.next = (uint16_t)(hold.before + 10u);
        hold.depart = signed_word(hold.next) >= 700;
        if (!hold.depart) set_word(car + CAR_RISE, hold.next);
        return hold;
    }

    const unsigned timer = mode == XTR_RECOVERY_WAIT ? CAR_LIFT : CAR_HEIGHT;
    hold.before = word(car + timer);
    hold.next = (uint16_t)(hold.before - 1u);
    set_word(car + timer, hold.next);
    if (!(hold.next & 0x8000u)) return hold;
    if (mode == XTR_RECOVERY_DELAY) {
        hold.depart = true;
    } else {
        hold.phase_marker = word(car + CAR_HEIGHT);
        hold.phase = word(car + CAR_PHASE);
        if (!hold.phase_marker) {
            set_word(car + CAR_HEIGHT, 1);
            hold.reloaded = 30;
        } else if (!hold.phase) {
            set_word(car + CAR_PHASE, 1);
            hold.reloaded = 70;
        } else {
            hold.depart = true;
        }
        if (hold.reloaded) set_word(car + timer, hold.reloaded);
    }
    return hold;
}

XtrHazardTick xtr_tick_hazard_clock(XtrEffectMemory memory, uint32_t driver)
{
    const uint8_t *car = span(memory, driver, CAR_PHASE + 2);
    XtrHazardTick tick = {.before = word(car + CAR_HEIGHT)};
    tick.next = (uint16_t)(tick.before - 1u);
    const int32_t age = signed_word(tick.next);
    tick.depart = age <= -100;
    if (age == -20) {
        tick.effect = XTR_HAZARD_BURST;
        tick.art = longword(car + CAR_LIFT);
    } else if (age > -40) {
        tick.effect = XTR_HAZARD_TRAIL;
    }
    return tick;
}

void xtr_apply_hazard_height(XtrEffectMemory memory, uint32_t driver, uint16_t height)
{
    uint8_t *car = span(memory, driver, CAR_CLEARANCE + 2);
    set_word(car + CAR_HEIGHT, height);
    set_word(car + CAR_CLEARANCE, half_word(height));
}

XtrReturnPlan xtr_start_car_return(XtrEffectMemory memory, uint32_t driver)
{
    uint8_t *car = span(memory, driver, CAR_CUE + 1);
    car[CAR_CUE] = 1;
    set_word(car + CAR_MODE, 21);
    set_word(car + CAR_RISE, 0);
    set_long(car + CAR_SPEED, 0);
    set_word(car + CAR_STEER, 0);

    const bool arena = (word(span(memory, RACE_MODE, 2)) & 0x8000u) != 0;
    uint32_t x, z;
    uint16_t heading;
    if (arena) {
        uint8_t *random = span(memory, GAME_RNG, 4);
        uint32_t seed = longword(random);
        const uint16_t spawn = xtr_race_random(&seed, 7);
        set_long(random, seed);
        set_word(car + CAR_CHECKPOINT, spawn);
        const uint32_t points = longword(span(memory, ARENA_SPAWNS, 4));
        x = longword(span(memory, points + 4 + 4u * spawn, 4));
        z = longword(span(memory, points + 0x24 + 4u * spawn, 4));
        heading = word(span(memory, points + 0x44 + 2u * spawn, 2));
    } else {
        const uint16_t checkpoint = word(car + CAR_CHECKPOINT);
        set_word(car + CAR_PREVIOUS_SURFACE, 0);
        const uint32_t points = longword(span(memory, TRACK_SPAWNS, 4));
        const uint8_t *point = span(memory, points + (uint32_t)(signed_word(checkpoint) * 4), 4);
        x = (uint32_t)word(point) << 17;
        z = (uint32_t)word(point + 2) << 17;
        const uint32_t gates = longword(span(memory, CHECKPOINTS, 4));
        heading = word(span(memory, gates + 4u + (uint32_t)(signed_word((uint16_t)(checkpoint * 2u)) * 8), 2));
    }
    const int32_t dx = signed_long(x - longword(car + CAR_X)) / TRANSFER_TICKS;
    const int32_t dz = signed_long(z - longword(car + CAR_Z)) / TRANSFER_TICKS;
    const int32_t turn = signed_word((uint16_t)(heading * 4u - word(car + CAR_HEADING)));
    const uint16_t angle = (uint16_t)(turn / TRANSFER_TICKS);
    const uint16_t remainder = (uint16_t)(turn % TRANSFER_TICKS);
    set_long(car + CAR_PHASE, (uint32_t)dx);
    set_long(car + CAR_RETURN_Z, (uint32_t)dz);
    set_word(car + CAR_LIFT, angle);
    set_word(car + CAR_HEIGHT, TRANSFER_TICKS);
    set_word(car + CAR_CLEARANCE, 50);
    return (XtrReturnPlan){(uint32_t)remainder << 16 | angle, arena};
}

XtrReturnTravel xtr_tick_return_travel(XtrEffectMemory memory, uint32_t driver)
{
    uint8_t *car = span(memory, driver, CAR_CONTACT_TIME + 2);
    const uint16_t heading = (uint16_t)(word(car + CAR_HEADING) + word(car + CAR_LIFT));
    set_word(car + CAR_HEADING, heading);
    set_word(car + CAR_RETURN_HEADING, heading);
    set_word(car + CAR_VIEW_HEADING, heading >> 2);
    const uint32_t x = longword(car + CAR_X) + longword(car + CAR_PHASE);
    const uint32_t z = longword(car + CAR_Z) + longword(car + CAR_RETURN_Z);
    set_long(car + CAR_X, x);
    set_long(car + CAR_Z, z);
    XtrReturnTravel travel = {.vector_table = memory.vectors + 2u * (heading >> 2)};
    travel.x_vector = (uint32_t)(signed_word(word(span(memory, travel.vector_table, 2))) * REAR_LENGTH);
    travel.z_vector = (uint32_t)(signed_word(word(span(memory, travel.vector_table + 0x168, 2))) * REAR_LENGTH);
    travel.rear_x = x - travel.x_vector;
    travel.rear_z = z + travel.z_vector;
    set_long(car + CAR_REAR_X, travel.rear_x);
    set_long(car + CAR_REAR_Z, travel.rear_z);
    travel.old_ticks = word(car + CAR_HEIGHT);
    set_word(car + CAR_HEIGHT, (uint16_t)(travel.old_ticks - 1u));
    if (travel.old_ticks == 1) {
        set_word(car + CAR_ROUTE_TIME, 24);
        set_word(car + CAR_ROUTE_STATE, UINT16_MAX);
        set_word(car + CAR_MODE, 18);
        set_word(car + CAR_HEIGHT, DROP_HEIGHT);
        set_word(car + CAR_SURFACE, 0);
        set_word(car + CAR_LIFT, 0);
        travel.field = longword(span(memory, RACE_FIELD, 4));
        set_long(car + CAR_PHASE, travel.field);
    }
    return travel;
}

static bool reserve_descent(XtrEffectMemory memory, uint8_t *car, uint32_t driver,
                            uint32_t sprite, XtrReturnDrop *drop)
{
    const uint16_t drivers = word(span(memory, DRIVER_COUNT, 2));
    if (!drivers || drivers > MAX_CARS) return false;
    drop->scanned = true;
    drop->checkpoint = word(car + CAR_CHECKPOINT);
    for (unsigned i = 0; i < drivers; ++i) {
        const uint32_t peer = CAR_ROSTER + CAR_STRIDE * i;
        if (peer == driver) continue;
        const uint8_t *other = span(memory, peer, CAR_CHECKPOINT + 2);
        if (word(other + CAR_MODE) == 18 && word(other + CAR_CHECKPOINT) == drop->checkpoint) {
            drop->step = XTR_DROP_BLOCKED;
            drop->peer = peer;
            drop->remaining = (uint16_t)(drivers - i - 1u);
            return true;
        }
    }
    drop->peer = CAR_ROSTER + CAR_STRIDE * drivers;
    drop->remaining = UINT16_MAX;

    if (word(car + CAR_DRIVER)) {
        set_word(car + CAR_ITEM, 0xfffb);
        XtrProjectileAllocation effect;
        if (!xtr_allocate_projectile(memory, driver, sprite, 5, UINT16_MAX, &effect)) return false;
        set_word(span(memory, effect.slot + 0x1c, 2), 200);
        set_word(car + CAR_ITEM_STATE, 21);
        set_long(car + CAR_ITEM_TIME, longword(span(memory, RACE_FIELD, 4)));
    }
    return true;
}

static bool finish_descent(XtrEffectMemory memory, uint8_t *car, XtrReturnDrop *drop)
{
    const uint16_t drivers = word(span(memory, DRIVER_COUNT, 2));
    if (!drivers || drivers > MAX_CARS) return false;
    set_word(car + CAR_MODE, 12);
    set_long(car + CAR_REVERSE, 0);
    set_word(car + CAR_CONTACT_TIME, 250);
    drop->step = XTR_DROP_LAND;
    drop->checkpoint = word(car + CAR_CHECKPOINT);
    drop->timestamp = longword(span(memory, RACE_FIELD, 4));
    drop->best_age = 0x7fffffffu;
    for (unsigned i = 0; i < drivers; ++i) {
        const uint32_t candidate = CAR_ROSTER + CAR_STRIDE * i;
        const uint8_t *other = span(memory, candidate, CAR_CHECKPOINT + 2);
        if (word(other + CAR_MODE) != 18 || word(other + CAR_CHECKPOINT) != drop->checkpoint) continue;
        drop->found_age = true;
        drop->last_age = drop->timestamp - longword(other + CAR_PHASE);
        if (signed_long(drop->last_age) < signed_long(drop->best_age)) {
            drop->best_age = drop->last_age;
            drop->raised_peer = candidate;
        }
    }
    drop->peer = CAR_ROSTER + CAR_STRIDE * drivers;
    drop->remaining = UINT16_MAX;
    if (drop->raised_peer) {
        uint8_t *height = span(memory, drop->raised_peer + CAR_HEIGHT, 2);
        drop->raised_peer_height = word(height);
        set_word(height, (uint16_t)(drop->raised_peer_height + 85u));
    }
    return true;
}

bool xtr_tick_return_drop(XtrEffectMemory memory, uint32_t driver, uint32_t sprite, XtrReturnDrop *drop)
{
    uint8_t *car = span(memory, driver, CAR_CONTACT_TIME + 2);
    *drop = (XtrReturnDrop){.before = word(car + CAR_HEIGHT), .step = XTR_DROP_FALL};
    uint16_t height = drop->before;
    if (signed_word(height) > DROP_HEIGHT) {
        drop->counted_down = true;
        set_word(car + CAR_HEIGHT, --height);
        if (height != DROP_HEIGHT) {
            drop->step = XTR_DROP_HOLD;
            return true;
        }
        height = DROP_HEIGHT - 1;
    } else if (height == DROP_HEIGHT) {
        if (!reserve_descent(memory, car, driver, sprite, drop)) return false;
        if (drop->step == XTR_DROP_BLOCKED) return true;
        height = DROP_HEIGHT - 1;
    }

    drop->velocity = word(car + CAR_LIFT);
    drop->height = (uint16_t)(height + drop->velocity);
    if (drop->height & 0x8000u) return finish_descent(memory, car, drop);
    if (drop->height >= DROP_HEIGHT) {
        drop->height = DROP_HEIGHT - 1;
        drop->velocity = 0;
    }
    set_word(car + CAR_HEIGHT, drop->height);
    set_word(car + CAR_CLEARANCE, drop->height >> 7);
    set_word(car + CAR_LIFT, (uint16_t)(drop->velocity - 37u));
    return true;
}
