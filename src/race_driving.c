#include "race_driving.h"
#include "launch_input.h"
#include "race_steering.h"
#include "race_throttle.h"
#include "race_surface.h"
#include "race_ground.h"
#include "race_ram.h"
#include "race_vehicle_contact.h"

enum {
    AI_SHIFT = 0x8e1408, STEERED = 0x8e1508, COASTING = 0x8e150c, OPPOSING_TURN = 0x8e150e,
    FIELD = 0x8e14b6, FIELD_MASK = 0x8e14c4, MATERIAL_MAP = 0x8e1fae,
    ACCEL_TABLES = 0x900f34, MATERIALS = 0x901bf8, GROUND_DISPATCH = 0x9170ba,
    DRIVER = 2, MODE = 4, HEIGHT = 6, VERTICAL = 8, ANIMATION = 0x0e, GROUND_EFFECT = 0x34,
    LAST_EFFECT = 0x36, TUNING = 0x3a, REVERSE_AFTER = 0x3c, ACCEL_CURVE = 0x40, BRAKING = 0x46,
    TYRE_GRIP = 0x48, TURN_STEP = 0x4c, TURN_LIMIT = 0x4e, CENTER_RATE = 0x50, STEER_RATE = 0x52,
    TRAVEL = 0x56, DIRECTION = 0x5a, HEADING = 0x5c, SPEED = 0x64, RESIDUAL = 0x66, SLIP = 0x6a,
    MOTION_HINT = 0x78, VIEW_HEADING = 0x8a, CUE = 0xb4, SOUND_STOP = 0xb5,
};

static void low_word(uint32_t *target, uint16_t word) { *target = (*target & 0xffff0000u) | word; }
static void logic(XtrCallbackState *f, unsigned width, uint32_t value)
{
    xtr_callback_keep_x(f, xtr_word_test(value, width).flags);
}

static void compare_word(XtrCallbackState *f, uint32_t left, uint32_t right)
{
    xtr_callback_keep_x(f, xtr_word_sum(left, right, 16, true).flags);
}

static void launch_boost(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t car = f->a[4];
    const uint16_t old_timer = xtr_ram_read16(m, car + VERTICAL);
    XtrLaunchInput input = {xtr_ram_read16(m, car + MODE), 0, old_timer};
    const bool active = xtr_launch_boost_tick(&input);
    xtr_callback_arithmetic(f, xtr_word_sum(old_timer, 1, 16, true).flags);
    xtr_ram_write16(m, car + VERTICAL, input.timer);
    if (!active) {
        xtr_ram_write16(m, car + MODE, input.mode);
        logic(f, 16, input.mode);
    }
    f->pc = XTR_DRIVE_SURFACE;
}

static void turn_car(XtrCallbackState *f, XtrEffectMemory m, bool left)
{
    const uint32_t car = f->a[4];
    XtrTurn turn = {
        xtr_ram_read16(m, car + STEER_RATE), xtr_ram_read16(m, car + SPEED),
        xtr_ram_read16(m, car + TURN_STEP), xtr_ram_read16(m, car + TURN_LIMIT), xtr_ram_read16(m, car + DRIVER) != 0,
    };
    const XtrTurnBoundary boundary = xtr_apply_turn(&turn, left, f->x);
    xtr_ram_write16(m, car + STEER_RATE, turn.rate);
    xtr_ram_write16(m, OPPOSING_TURN, boundary.reversing ? UINT16_MAX : 0);
    if (boundary.steering) xtr_ram_write16(m, STEERED, 1);
    if (boundary.load_d0) low_word(&f->d[0], boundary.d0);
    if (boundary.load_d1) low_word(&f->d[1], boundary.d1);
    if (boundary.load_d2_d4) {
        low_word(&f->d[2], boundary.d2);
        low_word(&f->d[4], boundary.d4);
    }
    /* Item dispatch replaces N/Z/V/C, retaining X. */
    f->x = boundary.extend;
    f->pc = XTR_DRIVE_ITEM;
}

static void throttle_car(XtrCallbackState *f, XtrEffectMemory m, bool accelerate, uint32_t next)
{
    const uint32_t car = f->a[4];
    const uint16_t shift = xtr_ram_read16(m, AI_SHIFT);
    XtrThrottle throttle = {
        xtr_ram_read16(m, car + SPEED), xtr_ram_read32(m, car + REVERSE_AFTER), xtr_ram_read32(m, FIELD),
        xtr_ram_read16(m, car + BRAKING), shift, xtr_ram_read16(m, car + DRIVER) != 0,
        xtr_ram_read16(m, car + MODE) == 10,
    };
    const uint32_t old_deadline = throttle.reverse_after;
    if (!accelerate && !throttle.speed) f->d[1] = old_deadline;
    const int curve = xtr_throttle_curve_index(&throttle, accelerate);
    uint16_t step = 0;
    if (curve >= 0) {
        const uint16_t bank = xtr_ram_read16(m, car + ACCEL_CURVE);
        low_word(&f->d[1], bank);
        f->a[0] = xtr_ram_read32(m, ACCEL_TABLES + 4u * xtr_ram_word_index(bank));
        step = xtr_ram_read16(m, f->a[0] + 2u * (uint32_t)curve);
        xtr_ram_write16(m, COASTING, 0);
    }
    const XtrThrottleBoundary result = xtr_throttle_tick(&throttle, accelerate, next != XTR_DRIVE_ITEM, step, f->x);
    xtr_ram_write16(m, car + SPEED, throttle.speed);
    if (throttle.reverse_after != old_deadline) xtr_ram_write32(m, car + REVERSE_AFTER, throttle.reverse_after);
    if (result.d0_is_deadline) f->d[0] = throttle.reverse_after;
    else low_word(&f->d[0], result.d0);
    if (result.ai_derate) low_word(&f->d[1], shift);
    f->x = result.extend;
    f->pc = next;
}

static void update_heading(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t car = f->a[4];
    XtrHeading heading = {
        xtr_ram_read32(m, car + HEADING), xtr_ram_read16(m, car + SPEED), xtr_ram_read16(m, car + STEER_RATE),
        xtr_ram_read16(m, car + CENTER_RATE), xtr_ram_read16(m, STEERED) != 0,
    };
    const uint16_t before = heading.rate;
    const XtrHeadingUpdate update = xtr_integrate_heading(&heading);
    if (before) {
        xtr_ram_write32(m, car + HEADING, heading.heading);
        f->d[5] = heading.heading;
        if (heading.steered) {
            xtr_ram_write16(m, car + SPEED, heading.speed);
            low_word(&f->d[2], update.drag);
        } else {
            xtr_ram_write16(m, car + STEER_RATE, heading.rate);
        }
    }
    low_word(&f->d[0], (uint16_t)(0u - update.rotation));
    f->pc = XTR_DRIVE_MOTION;
}

static void follow_surface(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t car = f->a[4];
    const uint32_t offset = xtr_surface_tile_offset(f->d[0], f->d[1]);
    const uint8_t material = xtr_ram_read8(m, xtr_ram_read32(m, MATERIAL_MAP) + offset);
    const uint32_t surface = MATERIALS + 8u * material;
    const bool coasting = xtr_ram_read16(m, COASTING) != 0;
    const XtrSurfaceSpeed speed = xtr_surface_speed(xtr_ram_read16(m, car + SPEED), xtr_ram_read16(m, surface + 2),
                                                    coasting);
    if (speed.set_reverse_deadline) xtr_ram_write32(m, car + REVERSE_AFTER, xtr_ram_read32(m, FIELD) + 9u);
    const bool motion_hint = speed.magnitude > 640 && speed.magnitude < 0x8000u && (xtr_ram_read16(m, FIELD_MASK) & 2u);
    xtr_ram_write16(m, car + MOTION_HINT, motion_hint ? 2 : 0);

    const XtrTravel body = {
        xtr_ram_read32(m, car + HEADING), xtr_ram_read32(m, car + TRAVEL), (uint16_t)speed.scaled_speed,
        xtr_ram_read16(m, car + TUNING), xtr_ram_read16(m, car + TYRE_GRIP), xtr_ram_read16(m, surface),
        coasting, xtr_ram_read16(m, OPPOSING_TURN) != 0,
    };
    const XtrTravelUpdate travel = xtr_surface_travel(&body);
    if (travel.heading_changed) {
        xtr_ram_write32(m, car + TRAVEL, travel.travel);
        f->d[3] = travel.angle_step;
    }
    xtr_ram_write16(m, car + DIRECTION, (uint16_t)travel.direction);
    xtr_ram_write16(m, car + VIEW_HEADING, (uint16_t)((uint16_t)(body.heading >> 8) >> 2));
    xtr_ram_write16(m, car + SLIP, travel.slip);

    f->a[1] = surface;
    f->d[2] = travel.heading_changed ? (uint32_t)travel.initial_left : material;
    f->d[4] = speed.scaled_speed;
    f->d[5] = travel.direction;
    f->d[6] = (travel.unrestricted_step & 0xffff0000u) | travel.slip;
    f->d[7] = travel.speed_adjustment;
    logic(f, 16, travel.slip);
    f->x = travel.extend;
    f->pc = XTR_DRIVE_SPRAY;
}

static void finish_dust(XtrCallbackState *f, XtrEffectMemory m, XtrTrailEmission trail, unsigned side)
{
    f->a[3] = trail.bank;
    if (trail.action == XTR_TRAIL_FULL) {
        low_word(&f->d[2], trail.previous_last);
        compare_word(f, f->d[2], 29);
    } else if (trail.action == XTR_TRAIL_SIDE) {
        low_word(&f->d[2], (uint16_t)side);
        f->d[6] = (trail.field >> side) & 1u;
        xtr_callback_arithmetic(f, xtr_word_sum(trail.previous_last, 1, 16, false).flags);
        logic(f, 16, 0xfffe);
    } else {
        f->a[0] = m.vectors;
        f->d[3] = (trail.x << 16) | (trail.x >> 17);
        f->d[2] = (trail.z << 16) | (trail.z >> 17);
        low_word(&f->d[6], trail.heading);
        f->x = (trail.z & 0x10000u) != 0;
        logic(f, 16, f->d[2]);
    }
}

bool xtr_drive_emit_trail(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrTrailEmission trail;
    if (!xtr_emit_car_trail(m, f->a[4], f->d[0], f->d[1], &trail)) return false;
    f->a[2] = trail.record;
    if (trail.action == XTR_TRAIL_NO_BANK) {
        logic(f, 32, 0);
        return true;
    }
    f->d[3] = trail.field;
    if (trail.action == XTR_TRAIL_OFF_FIELD) {
        low_word(&f->d[2], (uint16_t)(trail.field & 7u));
        compare_word(f, f->d[2], 4);
    } else {
        finish_dust(f, m, trail, 2);
    }
    return true;
}

static bool spray_surface(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrSurfaceSpray spray;
    if (!xtr_emit_surface_spray(m, f->a[4], f->a[1], f->d[0], f->d[1], (uint16_t)f->d[4], &spray)) return false;
    f->a[2] = spray.trail.record;
    if (spray.trail.action == XTR_TRAIL_NO_BANK) {
        logic(f, 32, 0);
        return true;
    }
    f->d[3] = spray.trail.field;
    if (f->d[4] & 0x8000u) f->x = 1;
    low_word(&f->d[7], spray.speed);
    if (spray.read_source) low_word(&f->d[6], spray.source);
    switch (spray.gate) {
    case XTR_SPRAY_SPEED_GATE: compare_word(f, spray.speed, spray.minimum); break;
    case XTR_SPRAY_SLIP_GATE: compare_word(f, spray.slip, 28); break;
    case XTR_SPRAY_PHASE_GATE:
        low_word(&f->d[2], spray.phase);
        compare_word(f, spray.phase, 1u << spray.side_bit);
        break;
    case XTR_SPRAY_OPEN: finish_dust(f, m, spray.trail, spray.side_bit); break;
    }
    return true;
}

static void item_draw(XtrCallbackState *f, XtrItemSelection selection)
{
    f->a[2] = selection.table;
    f->d[3] = selection.item;
    f->d[4] = xtr_ram_word_index((uint16_t)f->d[4]);
    f->d[5] = xtr_ram_word_index((uint16_t)f->d[5]);
    f->x = 1; /* Final shift of the range-39 draw. */
}

bool xtr_drive_collect_pickup(XtrCallbackState *f, XtrEffectMemory m, XtrSurfacePickup *result)
{
    XtrSurfacePickup pickup;
    if (!xtr_collect_surface_pickup(m, f->a[4], f->d[0], f->d[1], &pickup)) return false;
    if (pickup.step == XTR_PICKUP_MISSING) {
        f->a[3] = pickup.cell;
        f->d[2] = (f->d[0] << 16) | (f->d[0] >> 23);
        f->d[3] = pickup.previous_tile;
        f->x = (f->d[1] >> 31) != 0;
    } else if (pickup.step == XTR_PICKUP_COLLECTED) {
        f->a[3] = pickup.cell;
        f->d[2] = f->d[0];
        item_draw(f, pickup.selection);
    }
    logic(f, 16, 1);
    f->pc = XTR_VEHICLE_PROPOSE;
    if (result) *result = pickup;
    return true;
}

bool xtr_drive_select_item(XtrCallbackState *f, XtrEffectMemory m, bool forced)
{
    XtrItemSelection selection;
    if (!xtr_tick_race_item(m, f->a[4], forced, (uint8_t)f->d[6], &selection)) return false;
    if (forced) f->d[0] = 0;
    low_word(&f->d[forced ? 1 : 3], selection.state);
    f->pc = selection.dispatch ? selection.dispatch : forced ? XTR_DRIVE_MOTION : XTR_DRIVE_HEADING;
    switch (selection.step) {
    case XTR_ITEM_PASS:
        if (forced) compare_word(f, selection.state, 22);
        else logic(f, 16, selection.state);
        break;
    case XTR_ITEM_BUTTON:
        f->d[6] &= 0xffffff30u;
        logic(f, 8, f->d[6]);
        break;
    case XTR_ITEM_BLINK: case XTR_ITEM_CLEAR: case XTR_ITEM_WAIT:
        xtr_callback_arithmetic(f, xtr_word_sum(selection.timer, 1, 16, true).flags);
        if (selection.step == XTR_ITEM_CLEAR) logic(f, 16, 0);
        break;
    case XTR_ITEM_ROLL: case XTR_ITEM_STAGE: case XTR_ITEM_HELD:
        item_draw(f, selection);
        if (!forced) f->d[0] = selection.rolls;
        xtr_callback_arithmetic(f, xtr_word_sum(selection.rolls, 1, 16, true).flags);
        if (selection.step == XTR_ITEM_STAGE) logic(f, 16, selection.item);
        if (selection.step == XTR_ITEM_HELD) logic(f, 8, 0);
        break;
    default: return false;
    }
    return true;
}

bool xtr_drive_redraw_item(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrItemSelection selection;
    if (!xtr_redraw_race_item(m, f->a[4], &selection)) return false;
    item_draw(f, selection);
    f->d[0] = selection.draw;
    logic(f, 16, selection.item);
    f->pc = selection.dispatch;
    return true;
}

static void changed_word(XtrEffectMemory m, uint32_t address, uint16_t before, uint16_t after)
{
    if (before != after) xtr_ram_write16(m, address, after);
}

static XtrDrivingStatus ground_effect(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t car = f->a[4];
    const uint16_t surface = xtr_ram_read16(m, f->a[1] + 4);
    const uint16_t previous = xtr_ram_read16(m, car + GROUND_EFFECT);
    xtr_ram_write16(m, car + LAST_EFFECT, previous);
    xtr_ram_write16(m, car + GROUND_EFFECT, surface);
    low_word(&f->d[2], surface);
    logic(f, 16, surface);
    f->pc = XTR_VEHICLE_PROPOSE;
    if (!surface) return XTR_DRIVING_OK;
    if (surface > 14) return XTR_DRIVING_BAD_MATERIAL;
    f->a[2] = xtr_ram_read32(m, GROUND_DISPATCH + 4u * surface);
    if (surface == 3) return xtr_drive_collect_pickup(f, m, 0) ? XTR_DRIVING_OK : XTR_DRIVING_BAD_PICKUP;

    const XtrGroundCar before = {
        previous, xtr_ram_read16(m, car + MODE), (uint16_t)f->d[4], xtr_ram_read16(m, car + RESIDUAL),
        xtr_ram_read16(m, car + SLIP), xtr_ram_read16(m, car + MOTION_HINT), xtr_ram_read16(m, car + HEIGHT),
        xtr_ram_read16(m, car + ANIMATION), xtr_ram_read16(m, car + STEER_RATE), xtr_ram_read32(m, car + VERTICAL),
        xtr_ram_read32(m, car + TRAVEL), xtr_ram_read8(m, car + CUE), xtr_ram_read8(m, car + SOUND_STOP),
    };
    XtrGroundCar after = before;
    const XtrGroundResult result = xtr_ground_effect(&after, surface, xtr_ram_read16(m, FIELD_MASK));
    if (result == XTR_GROUND_UNLIFTED) return XTR_DRIVING_BAD_MATERIAL;
    changed_word(m, car + MODE, before.mode, after.mode);
    changed_word(m, car + HEIGHT, before.height, after.height);
    changed_word(m, car + ANIMATION, before.animation_tag, after.animation_tag);
    changed_word(m, car + RESIDUAL, before.residual, after.residual);
    changed_word(m, car + SLIP, before.slip, after.slip);
    changed_word(m, car + MOTION_HINT, before.motion_hint, after.motion_hint);
    if (before.vertical_state != after.vertical_state) xtr_ram_write32(m, car + VERTICAL, after.vertical_state);
    if (before.travel != after.travel) xtr_ram_write32(m, car + TRAVEL, after.travel);
    if (before.cue != after.cue) xtr_ram_write8(m, car + CUE, after.cue);
    if (before.sound_stop != after.sound_stop) xtr_ram_write8(m, car + SOUND_STOP, after.sound_stop);

    if (result == XTR_GROUND_STOPPED) {
        xtr_ram_write16(m, car + SPEED, 0);
        f->d[4] = 0;
    } else {
        low_word(&f->d[4], after.speed);
    }
    return XTR_DRIVING_OK;
}

XtrDrivingStatus xtr_drive_car_step(XtrCallbackState *f, XtrEffectMemory m)
{
    switch (f->pc) {
    case XTR_DRIVE_ACCELERATE: throttle_car(f, m, true, XTR_DRIVE_ITEM); break;
    case XTR_DRIVE_BRAKE: throttle_car(f, m, false, XTR_DRIVE_ITEM); break;
    case XTR_DRIVE_ACCELERATE_LEFT: throttle_car(f, m, true, XTR_DRIVE_STEER_LEFT); break;
    case XTR_DRIVE_ACCELERATE_RIGHT: throttle_car(f, m, true, XTR_DRIVE_STEER_RIGHT); break;
    case XTR_DRIVE_BRAKE_LEFT: throttle_car(f, m, false, XTR_DRIVE_STEER_LEFT); break;
    case XTR_DRIVE_BRAKE_RIGHT: throttle_car(f, m, false, XTR_DRIVE_STEER_RIGHT); break;
    case XTR_DRIVE_STEER_LEFT: turn_car(f, m, true); break;
    case XTR_DRIVE_STEER_RIGHT: turn_car(f, m, false); break;
    case XTR_DRIVE_HEADING: update_heading(f, m); break;
    case XTR_DRIVE_BOOST: launch_boost(f, m); break;
    case XTR_DRIVE_SURFACE: follow_surface(f, m); break;
    case XTR_DRIVE_SPRAY:
        if (!spray_surface(f, m)) return XTR_DRIVING_BAD_SPRAY;
        f->pc = XTR_DRIVE_GROUND;
        break;
    case XTR_DRIVE_GROUND: return ground_effect(f, m);
    case XTR_DRIVE_PICKUP: return xtr_drive_collect_pickup(f, m, 0) ? XTR_DRIVING_OK : XTR_DRIVING_BAD_PICKUP;
    default: return XTR_DRIVING_BAD_ENTRY;
    }
    return XTR_DRIVING_OK;
}
