#include "race_recovery_update.h"
#include "race_car_recovery.h"
#include "race_driving.h"
#include "race_ram.h"

enum { LAND_BOUNCE = 0x916398 };

static void low_word(uint32_t *d, uint16_t v) { *d = (*d & 0xffff0000u) | v; }

static void logic(XtrCallbackState *f, unsigned bits, uint32_t value)
{
    xtr_callback_keep_x(f, xtr_word_test(value, bits).flags);
}

static void compare(XtrCallbackState *f, unsigned bits, uint32_t left, uint32_t right)
{
    xtr_callback_keep_x(f, xtr_word_sum(left, right, bits, true).flags);
}

static uint16_t arithmetic_word(XtrCallbackState *f, uint32_t a, uint32_t b, bool subtract)
{
    const XtrWordResult r = xtr_word_sum(a, b, 16, subtract);
    xtr_callback_arithmetic(f, r.flags);
    return (uint16_t)r.value;
}

static void hold_car(XtrCallbackState *f, XtrEffectMemory m)
{
    const XtrRecoveryHoldMode mode = f->pc == XTR_RECOVERY_LIFT ? XTR_RECOVERY_RISE :
                                     f->pc == XTR_RECOVERY_WAIT_PHASE ? XTR_RECOVERY_WAIT : XTR_RECOVERY_DELAY;
    const XtrRecoveryHold hold = xtr_tick_recovery_hold(m, f->a[4], mode);
    if (mode == XTR_RECOVERY_RISE) {
        low_word(&f->d[4], arithmetic_word(f, hold.before, 10, false));
        compare(f, 16, hold.next, 700);
        if (!hold.depart) logic(f, 16, hold.next);
    } else {
        arithmetic_word(f, hold.before, 1, true);
        if (hold.reloaded) logic(f, 16, hold.reloaded);
        else if (mode == XTR_RECOVERY_WAIT && hold.depart) logic(f, 16, hold.phase);
    }
    f->pc = hold.depart ? XTR_RECOVERY_BEGIN : XTR_RECOVERY_DRIVER_TAIL;
}

static bool hazard_tick(XtrCallbackState *f, XtrEffectMemory m, const XtrRecoveryEffects *effects)
{
    const XtrHazardTick tick = xtr_tick_hazard_clock(m, f->a[4]);
    low_word(&f->d[4], arithmetic_word(f, tick.before, 1, true));
    if (tick.effect == XTR_HAZARD_BURST) {
        f->d[3] = tick.art;
        logic(f, 32, tick.art);
        if (!effects->burst(f, m)) return false;
    } else if (tick.effect == XTR_HAZARD_TRAIL) {
        compare(f, 16, tick.next, 0xffd8);
        if (!xtr_drive_emit_trail(f, m)) return false;
    }
    compare(f, 16, tick.next, 0xff9c);
    if (tick.depart) {
        f->pc = XTR_RECOVERY_BEGIN;
    } else {
        xtr_apply_hazard_height(m, f->a[4], tick.next);
        low_word(&f->d[4], (uint16_t)((tick.next >> 1) | (tick.next & 0x8000u)));
        f->x = (tick.next & 1u) != 0;
        logic(f, 16, f->d[4]);
        f->pc = XTR_RECOVERY_DRIVER_TAIL;
    }
    return true;
}

static void transfer_car(XtrCallbackState *f, XtrEffectMemory m)
{
    const XtrReturnTravel travel = xtr_tick_return_travel(m, f->a[4]);
    f->a[0] = travel.vector_table;
    f->d[0] = travel.z_vector;
    f->d[1] = travel.x_vector;
    f->d[2] = travel.rear_x;
    f->d[3] = travel.rear_z;
    arithmetic_word(f, travel.old_ticks, 1, true);
    if (travel.old_ticks == 1) logic(f, 32, travel.field);
    f->pc = travel.old_ticks == 1 ? XTR_RECOVERY_DROP : XTR_RECOVERY_DRIVER_TAIL;
}

static bool drop_car(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrReturnDrop drop;
    if (!xtr_tick_return_drop(m, f->a[4], f->a[5], &drop)) return false;
    f->pc = XTR_RECOVERY_DRIVER_TAIL;
    low_word(&f->d[4], drop.before);
    if (drop.scanned || drop.step == XTR_DROP_LAND) {
        f->a[1] = drop.peer;
        low_word(&f->d[3], drop.checkpoint);
        low_word(&f->d[5], drop.remaining);
    }
    switch (drop.step) {
    case XTR_DROP_HOLD:
        arithmetic_word(f, drop.before, 1, true);
        compare(f, 16, drop.before - 1u, 0x1900);
        break;
    case XTR_DROP_BLOCKED:
        f->x = 0;
        compare(f, 16, drop.checkpoint, drop.checkpoint);
        break;
    case XTR_DROP_FALL:
        low_word(&f->d[4], (uint16_t)(drop.height >> 7));
        arithmetic_word(f, drop.velocity, 0xffdb, false);
        break;
    case XTR_DROP_LAND:
        low_word(&f->d[4], drop.height);
        f->d[2] = drop.best_age;
        f->x = 0;
        if (drop.found_age) {
            f->d[4] = drop.last_age;
            f->x = drop.timestamp < drop.timestamp - drop.last_age;
        }
        compare(f, 32, drop.best_age, UINT32_C(0x7fffffff));
        if (drop.raised_peer) {
            f->a[0] = drop.raised_peer;
            arithmetic_word(f, drop.raised_peer_height, 85, false);
        }
        f->pc = LAND_BOUNCE;
        break;
    }
    return true;
}

bool xtr_car_recovery_step(XtrCallbackState *f, XtrEffectMemory m, const XtrRecoveryEffects *effects)
{
    switch (f->pc) {
    case XTR_RECOVERY_LIFT: case XTR_RECOVERY_WAIT_PHASE: case XTR_RECOVERY_DELAY_PHASE:
        hold_car(f, m);
        return true;
    case XTR_RECOVERY_HAZARD:
        return hazard_tick(f, m, effects);
    case XTR_RECOVERY_BEGIN: {
        if (!effects->clear_item(f, m)) return false;
        const XtrReturnPlan plan = xtr_start_car_return(m, f->a[4]);
        f->d[4] = plan.angle_division;
        if (plan.arena) f->d[5] = xtr_ram_word_index((uint16_t)f->d[5]);
        transfer_car(f, m);
        return true;
    }
    case XTR_RECOVERY_TRAVEL:
        transfer_car(f, m);
        return true;
    case XTR_RECOVERY_DROP:
        return drop_car(f, m);
    default:
        return false;
    }
}
