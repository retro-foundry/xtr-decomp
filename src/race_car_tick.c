#include "race_car_tick.h"
#include "race_car_motion.h"
#include "race_driver_notice.h"
#include "race_driving.h"
#include "race_extra_view.h"
#include "race_ram.h"
#include "race_recovery_update.h"
#include "race_vehicle_contact.h"

enum {
    ROSTER = 0x8e16da, CAR_STRIDE = 0xe2, RACE_PROGRESS = 0x91758a,
    LEGACY_DISPLAY_TOKEN = 0xdff000, FORCE_ITEM_MOVEMENT = 0x916246,
};

static void low_word(uint32_t *d, uint16_t word) { *d = (*d & 0xffff0000u) | word; }
static void logic(XtrCallbackState *f, unsigned width, uint32_t value)
{
    xtr_callback_keep_x(f, xtr_word_test(value, width).flags);
}
static void compare(XtrCallbackState *f, unsigned width, uint32_t left, uint32_t right)
{
    xtr_callback_keep_x(f, xtr_word_sum(left, right, width, true).flags);
}

static XtrWordResult arithmetic(XtrCallbackState *f, unsigned width, uint32_t left, uint32_t right, bool sub)
{
    const XtrWordResult r = xtr_word_sum(left, right, width, sub);
    xtr_callback_arithmetic(f, r.flags);
    return r;
}

static uint32_t pop(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t packed = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
    return packed;
}

static bool begin_field(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrCarFrame frame;
    if (!xtr_begin_car_frame(m, &frame)) return false;
    if (frame.finish_request == 1) {
        compare(f, 16, frame.finish_request, 1);
        f->pc = pop(f, m);
    } else {
        f->a[4] = ROSTER;
        low_word(&f->d[7], (uint16_t)arithmetic(f, 16, frame.drivers, 1, true).value);
        f->pc = XTR_CAR_DRIVER_BEGIN;
    }
    return true;
}

static bool begin_driver(XtrCallbackState *f, XtrEffectMemory m)
{
    static const uint32_t entry[] = {
        [XTR_DRIVE_NEUTRAL] = XTR_DRIVE_ITEM,
        [XTR_DRIVE_FORWARD] = XTR_DRIVE_ACCELERATE, [XTR_DRIVE_REVERSE] = XTR_DRIVE_BRAKE,
        [XTR_DRIVE_LEFT] = XTR_DRIVE_STEER_LEFT, [XTR_DRIVE_RIGHT] = XTR_DRIVE_STEER_RIGHT,
        [XTR_DRIVE_LEFT_FORWARD] = XTR_DRIVE_ACCELERATE_LEFT, [XTR_DRIVE_RIGHT_FORWARD] = XTR_DRIVE_ACCELERATE_RIGHT,
        [XTR_DRIVE_LEFT_REVERSE] = XTR_DRIVE_BRAKE_LEFT, [XTR_DRIVE_RIGHT_REVERSE] = XTR_DRIVE_BRAKE_RIGHT,
        [XTR_DRIVE_FORCED] = FORCE_ITEM_MOVEMENT,
    };
    XtrCarDriverStep driver;
    if (!xtr_prepare_car_driver(m, f->a[4], (uint16_t)f->d[7], &driver)) return false;
    f->d[6] = driver.suppress_controls ? 0 : (f->d[6] & 0xffffff00u) | driver.controls;
    low_word(&f->d[3], driver.controls & 15u);
    if (driver.mode == 12) compare(f, 16, driver.clearance, 3);
    else compare(f, 16, driver.mode, 12);
    f->pc = entry[driver.command];
    f->a[7] -= 4;
    xtr_ram_write32(m, f->a[7], f->d[7]);
    return true;
}

static void end_driver(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t saved_count = pop(f, m);
    const XtrCarLapClock lap = xtr_tick_car_lap_clock(m, f->a[4]);
    f->d[7] = saved_count;
    logic(f, 16, lap.lap);
    if (lap.lap) {
        logic(f, 16, lap.finished);
        if (!lap.finished && (arithmetic(f, 16, lap.clock, 2, false).flags & XTR_FLAG_NEGATIVE))
            logic(f, 16, 0xfffc);
    }
    f->a[4] += CAR_STRIDE;
    const uint16_t remaining = (uint16_t)(saved_count - 1u);
    low_word(&f->d[7], remaining);
    f->pc = remaining != UINT16_MAX ? XTR_CAR_DRIVER_BEGIN : XTR_CAR_FIELD_END;
}

static bool motion_phase(XtrCallbackState *f, XtrEffectMemory m)
{
    static const uint32_t entry[] = {
        [XTR_CAR_TRACTION] = XTR_DRIVE_SURFACE, [XTR_CAR_LAUNCH_BOOST] = XTR_DRIVE_BOOST,
        [XTR_CAR_SPIN] = XTR_CAR_SPIN_TICK, [XTR_CAR_AIRBORNE] = XTR_CAR_FLIGHT,
        [XTR_CAR_RETURN_FALL] = XTR_RECOVERY_DROP, [XTR_CAR_RECOVERY_DELAY] = XTR_RECOVERY_DELAY_PHASE,
        [XTR_CAR_RECOVERY_WAIT] = XTR_RECOVERY_WAIT_PHASE, [XTR_CAR_RETURN_TRAVEL] = XTR_RECOVERY_TRAVEL,
        [XTR_CAR_HAZARD_EFFECT] = XTR_RECOVERY_HAZARD, [XTR_CAR_RETURN_RISE] = XTR_RECOVERY_LIFT,
    };
    const uint16_t offset = (uint16_t)arithmetic(f, 16, 0, f->d[0], true).value;
    const XtrCarMotionEntry motion = xtr_begin_car_motion(m, f->a[4], offset);
    if (motion.phase >= XTR_CAR_INVALID_PHASE) return false;
    f->d[0] = motion.x;
    f->d[1] = motion.z;
    low_word(&f->d[4], motion.mode);
    logic(f, 16, motion.mode);
    f->pc = entry[motion.phase];
    if (motion.mode) f->a[1] = f->pc;
    return true;
}

static void fly(XtrCallbackState *f, XtrEffectMemory m)
{
    const XtrCarFlight flight = xtr_tick_car_flight(m, f->a[4], f->pc == XTR_CAR_LAND_BOUNCE);
    f->x = flight.extend;
    switch (flight.step) {
    case XTR_FLIGHT_TRACTION:
        low_word(&f->d[4], flight.height);
        compare(f, 16, flight.height, 3);
        f->pc = XTR_DRIVE_SURFACE;
        break;
    case XTR_FLIGHT_GLIDE: case XTR_FLIGHT_BOUNCE:
        low_word(&f->d[4], flight.speed);
        low_word(&f->d[5], flight.heading);
        logic(f, 16, flight.step == XTR_FLIGHT_BOUNCE ? UINT16_MAX : flight.heading);
        f->pc = XTR_VEHICLE_PROPOSE;
        break;
    case XTR_FLIGHT_LANDED: case XTR_FLIGHT_SETTLED:
        low_word(&f->d[4], flight.step == XTR_FLIGHT_LANDED ? flight.height : 0);
        logic(f, 16, flight.step == XTR_FLIGHT_LANDED ? flight.landing_phase : 0);
        if (flight.step == XTR_FLIGHT_SETTLED) f->c = flight.extend;
        f->pc = XTR_CAR_MODE_CLEAR;
        break;
    }
}

static bool wrong_way(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrWrongWayStep step;
    if (!xtr_tick_wrong_way(m, f->a[4], f->x != 0, &step)) return false;
    if (step.checked_heading) {
        low_word(&f->d[0], step.heading_gap);
        low_word(&f->d[1], step.gate_offset);
        f->a[0] = step.gate_table;
    }
    if (step.prepared_notice) {
        low_word(&f->d[4], XTR_WRONG_WAY_NOTICE);
        low_word(&f->d[5], XTR_WRONG_WAY_TEXT);
        low_word(&f->d[6], XTR_WRONG_WAY_ROWS);
        low_word(&f->d[7], step.player);
    }
    f->x = step.extend;
    switch (step.condition) {
    case XTR_NOTICE_TEST_WORD: logic(f, 16, step.left); break;
    case XTR_NOTICE_COMPARE_WORD: compare(f, 16, step.left, step.right); break;
    case XTR_NOTICE_COMPARE_LONG: compare(f, 32, step.left, step.right); break;
    case XTR_NOTICE_SUBTRACT_WORD: arithmetic(f, 16, step.left, step.right, true); break;
    }
    f->pc = XTR_CAR_DRIVER_END;
    return true;
}

static bool update_view(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrExtraView view;
    if (!xtr_update_extra_view(m, &view)) return false;
    f->a[0] = m.vectors;
    f->a[1] = XTR_EXTRA_VIEW_RECORD;
    f->a[2] = XTR_EXTRA_VIEW_CONFIG;
    f->a[4] = view.source;
    low_word(&f->d[6], view.mode);

    if (view.mode & 0x8000u) {
        f->d[0] = view.follow.rear_x;
        f->d[1] = view.follow.rear_z;
        f->d[2] = view.follow.z_vector;
        f->d[3] = view.follow.x_vector;
        low_word(&f->d[4], view.follow.distance);
        low_word(&f->d[5], view.follow.yaw);
        f->x = view.follow.extend;
        logic(f, 32, view.follow.travel_heading);
    } else {
        f->a[3] = view.trackside.points;
        f->d[0] = view.trackside.last_distance;
        f->d[1] = view.trackside.last_z_squared;
        f->d[4] = view.trackside.best_distance;
        low_word(&f->d[2], view.trackside.dz);
        low_word(&f->d[3], view.trackside.dz);
        low_word(&f->d[4], view.trackside.dx);
        low_word(&f->d[5], view.trackside.point);
        low_word(&f->d[6], view.trackside.point);
        low_word(&f->d[7], view.trackside.count);
        if (view.trackside.dx && view.trackside.dz) {
            const XtrBearingLookup lookup = view.trackside.lookup;
            f->a[0] = m.angles + (uint32_t)lookup.offset;
            f->d[0] = lookup.scaled_sample;
            f->d[1] = lookup.leading_zeros;
            f->d[2] = lookup.shift;
            low_word(&f->d[3], lookup.quadrant);
        } else if (view.trackside.dz) {
            f->d[0] = 0;
        }
        low_word(&f->d[0], (uint16_t)(2u * view.trackside.x));
        low_word(&f->d[1], (uint16_t)(2u * view.trackside.z));
        f->x = (view.trackside.z & 0x8000u) != 0;
        logic(f, 16, f->d[1]);
    }
    return true;
}

bool xtr_car_open_extra_view(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t views = xtr_prepare_extra_view(m);
    f->a[4] = XTR_EXTRA_VIEW_CONFIG;
    compare(f, 16, views, XTR_RACE_MAX_LOCAL_VIEWS);
    if (views != XTR_RACE_MAX_LOCAL_VIEWS) {
        f->a[3] = XTR_PRIMARY_CAR;
        if (!update_view(f, m)) return false;
    }
    f->pc = XTR_CAR_ROSTER_SETUP;
    return true;
}

static bool end_field(XtrCallbackState *f, XtrEffectMemory m)
{
    if (f->pc == XTR_CAR_FIELD_END && xtr_extra_view_enabled(m) && !update_view(f, m)) return false;
    const uint16_t checkpoints = xtr_race_checkpoint_count(m);
    logic(f, 16, checkpoints);
    if (checkpoints) {
        f->pc = RACE_PROGRESS;
    } else {
        f->a[6] = LEGACY_DISPLAY_TOKEN;
        f->pc = pop(f, m);
    }
    return true;
}

XtrCarTickStatus xtr_car_tick(XtrCallbackState *f, XtrEffectMemory m)
{
    switch (f->pc) {
    case XTR_CAR_FIELD_BEGIN: return begin_field(f, m) ? XTR_CAR_TICK_OK : XTR_CAR_TICK_BAD_ROSTER;
    case XTR_CAR_DRIVER_BEGIN: return begin_driver(f, m) ? XTR_CAR_TICK_OK : XTR_CAR_TICK_BAD_DRIVER;
    case XTR_CAR_DRIVER_END: end_driver(f, m); break;
    case XTR_DRIVE_MOTION: return motion_phase(f, m) ? XTR_CAR_TICK_OK : XTR_CAR_TICK_BAD_MOTION;
    case XTR_CAR_FLIGHT: case XTR_CAR_LAND_BOUNCE: fly(f, m); break;
    case XTR_CAR_SPIN_TICK:
        f->d[4] = xtr_tick_car_spin(m, f->a[4]);
        arithmetic(f, 32, f->d[4], 0x200, true);
        f->pc = f->n ? XTR_CAR_MODE_CLEAR : XTR_DRIVE_SURFACE;
        break;
    case XTR_CAR_MODE_CLEAR:
        xtr_clear_car_mode(m, f->a[4]);
        logic(f, 16, 0);
        f->pc = XTR_DRIVE_SURFACE;
        break;
    case XTR_CAR_WRONG_WAY: return wrong_way(f, m) ? XTR_CAR_TICK_OK : XTR_CAR_TICK_BAD_NOTICE;
    case XTR_CAR_FIELD_END: case XTR_CAR_FIELD_PROGRESS:
        return end_field(f, m) ? XTR_CAR_TICK_OK : XTR_CAR_TICK_BAD_VIEW;
    case XTR_CAR_VIEW_TICK:
        if (!update_view(f, m)) return XTR_CAR_TICK_BAD_VIEW;
        f->pc = pop(f, m);
        break;
    default: return XTR_CAR_TICK_BAD_ENTRY;
    }
    return XTR_CAR_TICK_OK;
}
