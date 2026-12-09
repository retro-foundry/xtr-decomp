#include "race_weapon_step.h"
#include "race_driving.h"
#include "race_projectile_pool.h"
#include "race_ram.h"

static uint32_t sprite_position(uint32_t value)
{
    return (value << 16) | (value >> 17);
}

static uint16_t previous_transient_slot(XtrEffectSpawn spawn)
{
    return spawn.original_sprite_last == XTR_TRANSIENT_SPRITES - 1 ? UINT16_MAX : spawn.original_sprite_last;
}

static void apply_launch(XtrCallbackState *f, XtrEffectMemory m, XtrProjectileLaunch launch)
{
    f->a[5] = launch.sprite;
    if (launch.full) {
        xtr_callback_word(&f->d[0], launch.previous_last);
        xtr_callback_word(&f->d[1], UINT16_MAX);
    } else {
        f->a[0] = m.vectors;
        f->d[0] = sprite_position(launch.x);
        f->d[1] = sprite_position(launch.z);
        f->d[2] = launch.cosine_offset;
        f->d[3] = launch.sine_offset;
        xtr_callback_word(&f->d[4], launch.scale);
        xtr_callback_word(&f->d[5], launch.heading);
        f->x = (launch.z & 0x10000u) != 0;
    }
    xtr_callback_test(f, 16, f->d[1]);
}

static void apply_allocation(XtrCallbackState *f, XtrEffectMemory m, XtrProjectileAllocation allocation)
{
    f->a[3] = allocation.slot;
    xtr_callback_sum(f, 16, allocation.previous_last, 1, false);
    xtr_callback_test(f, 32, xtr_ram_read32(m, allocation.slot + 20));
}

static bool launch_sprite(XtrCallbackState *f, XtrEffectMemory m, bool forward)
{
    XtrProjectileLaunch launch;
    if (!xtr_launch_projectile_sprite(m, f->a[4], forward, &launch)) return false;
    apply_launch(f, m, launch);
    return true;
}

static bool allocate_shot(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrProjectileAllocation shot;
    if (!xtr_allocate_projectile(m, f->a[4], f->a[5], (uint16_t)f->d[6], (uint16_t)f->d[5], &shot)) return false;
    apply_allocation(f, m, shot);
    return true;
}

bool xtr_projectile_land(XtrCallbackState *f, XtrEffectMemory m)
{
    f->a[4] = xtr_ram_read32(m, f->a[2] + 30);
    XtrProjectileLaunch launch;
    XtrProjectileAllocation shot;
    if (!xtr_land_moving_projectile(m, f->a[2], f->a[1], (uint16_t)f->d[6], &launch, &shot)) return false;
    if (launch.full) f->x = 0; /* The preceding sprite decrement did not borrow. */
    apply_launch(f, m, launch);
    if (!launch.full) {
        apply_allocation(f, m, shot);
        xtr_callback_test(f, 32, 0x9078f8);
    }
    return true;
}

bool xtr_projectile_spawn(XtrCallbackState *f, XtrEffectMemory m, uint32_t entry)
{
    const bool track = entry == XTR_PROJECTILE_TRACK_BURST, brief = entry == XTR_PROJECTILE_SHORT_BURST;
    XtrEffectSpawn spawn;
    const bool valid = track ? xtr_spawn_track_effect(m, f->d[0], f->d[1], f->d[3], &spawn) :
                               xtr_replace_projectile_sprite(m, f->a[1], brief, &spawn);
    if (!valid) return false;
    f->a[5] = spawn.sprite;
    f->a[1] = spawn.controller;
    if (track) f->d[2] = sprite_position(f->d[1]);
    else xtr_callback_word(&f->d[2], previous_transient_slot(spawn));
    xtr_callback_sum(f, 16, spawn.previous_controller_last, 1, false);
    xtr_callback_test(f, 16, track ? 5 : brief ? 10 : 8);
    return true;
}

static bool break_prop(XtrCallbackState *f, XtrEffectMemory m, bool fade)
{
    XtrTrackDebris debris;
    if (!xtr_break_track_sprite(m, f->a[1], f->a[2], f->a[4], fade, &debris)) return false;
    f->a[1] = debris.spawn.controller;
    f->a[5] = debris.spawn.sprite;
    if (fade) {
        if (debris.below_floor) f->d[0] = 0;
        xtr_callback_word(&f->d[0], debris.vertical_or_offset);
        xtr_callback_word(&f->d[2], previous_transient_slot(debris.spawn));
        xtr_callback_sum(f, 16, debris.spawn.previous_controller_last, 1, false);
        xtr_callback_test(f, 16, 10);
    } else {
        xtr_callback_word(&f->d[0], debris.vertical_or_offset);
        if (debris.below_floor) f->d[2] = 0;
        xtr_callback_word(&f->d[2], (uint16_t)((debris.speed >> 4) | ((debris.speed & 0x8000u) ? 0xf000u : 0)));
        f->x = (debris.speed & 8u) != 0;
        xtr_callback_test(f, 16, 0);
    }
    return true;
}

bool xtr_projectile_wreck(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrCarWreck wreck;
    if (!xtr_trigger_car_wreck(m, f->a[4], &wreck)) return false;
    f->a[0] = m.vectors;
    f->d[0] = wreck.x;
    f->d[1] = wreck.z;
    if (wreck.suppressed) {
        xtr_callback_test(f, 32, wreck.z);
        return true;
    }
    f->a[5] = wreck.effect.sprite;
    f->a[1] = wreck.effect.controller;
    xtr_callback_word(&f->d[2], previous_transient_slot(wreck.effect));
    f->d[3] = (wreck.z << 16) | wreck.art_or_height;
    xtr_callback_sum(f, 16, wreck.effect.previous_controller_last, 1, false);
    xtr_callback_test(f, 16, 10);
    return true;
}

bool xtr_projectile_action(XtrCallbackState *f, XtrEffectMemory m, uint32_t entry)
{
    switch (entry) {
    case XTR_PROJECTILE_BURST: case XTR_PROJECTILE_SHORT_BURST: case XTR_PROJECTILE_TRACK_BURST:
        return xtr_projectile_spawn(f, m, entry);
    case XTR_PROJECTILE_REAR: case XTR_PROJECTILE_FORWARD:
        return launch_sprite(f, m, entry == XTR_PROJECTILE_FORWARD);
    case XTR_PROJECTILE_ALLOCATE: return allocate_shot(f, m);
    case XTR_PROJECTILE_TRACK_DEBRIS: case XTR_PROJECTILE_TRACK_FADE:
        return break_prop(f, m, entry == XTR_PROJECTILE_TRACK_FADE);
    case XTR_PROJECTILE_WRECK: return xtr_projectile_wreck(f, m);
    case XTR_PROJECTILE_MARK_BOUNDARY: {
        bool extend;
        if (!xtr_mark_primary_sprite_boundary(m, &extend)) return false;
        f->x = extend;
        xtr_callback_test(f, 16, UINT16_MAX);
        return true;
    }
    default: return false;
    }
}

static void ballistic_speed(XtrCallbackState *f, uint16_t speed)
{
    xtr_callback_word(&f->d[5], speed);
    xtr_callback_sum(f, 16, (uint16_t)(speed - 25), 25, false);
    xtr_callback_test(f, 16, speed);
}

static bool fire_volley(XtrCallbackState *f, XtrEffectMemory m, unsigned item)
{
    XtrItemVolley volley;
    if (!xtr_fire_item_volley(m, f->a[4], item, &volley)) return false;
    f->pc = XTR_DRIVE_HEADING;
    if (item == 20) {
        f->d[0] = xtr_callback_sum(f, 32, volley.field, volley.last_shot, true);
        xtr_callback_compare(f, 32, f->d[0], 50);
        if (!volley.fired && !volley.refused) return true;
    }
    xtr_callback_word(&f->d[6], item == 19 ? 13 : 7);
    if (volley.fired) {
        apply_launch(f, m, volley.completed);
        apply_allocation(f, m, volley.allocation);
        if (item == 19) ballistic_speed(f, volley.shot_speed);
        else xtr_callback_test(f, 32, 0x90756a);
        if (volley.heading_offset) {
            const uint32_t turn = xtr_callback_sum(f, 16, volley.heading_before, volley.heading_offset, true);
            if (volley.wrapped) xtr_callback_sum(f, 16, turn, 720, false);
        }
    }
    if (volley.refused) apply_launch(f, m, volley.launch);
    return true;
}

static void finish_track_or_arena(XtrCallbackState *f, uint16_t mode, uint16_t speed)
{
    if (mode & 0x8000u) xtr_callback_sum(f, 16, speed, 3040, true);
    else xtr_callback_test(f, 16, mode);
}

static bool fire_single_item(XtrCallbackState *f, XtrEffectMemory m, uint16_t item)
{
    XtrSingleItem shot;
    if (!xtr_fire_single_item(m, f->a[4], item, &shot)) return false;
    xtr_callback_word(&f->d[6], item);
    apply_launch(f, m, shot.launch);
    f->pc = XTR_DRIVE_HEADING;
    if (shot.launch.full) return true;
    if (shot.allocation.slot) apply_allocation(f, m, shot.allocation);
    switch (item) {
    case 9: case 17:
        if (item == 9) f->x = 1; /* The item-ID negations are not followed by allocation. */
        xtr_callback_test(f, 32, shot.art);
        break;
    case 4: case 15: {
        xtr_callback_word(&f->d[5], shot.shot_speed);
        const uint32_t turn = xtr_callback_sum(f, 16, shot.launch.heading, 360, true);
        if (turn & 0x8000u) xtr_callback_sum(f, 16, turn, 720, false);
        break;
    }
    case 13: ballistic_speed(f, shot.shot_speed); break;
    case 2: case 12:
        if (shot.race_mode & 0x8000u) {
            f->d[0] = shot.waypoint;
            f->d[4] = xtr_ram_word_index((uint16_t)f->d[4]);
            f->d[5] = xtr_ram_word_index((uint16_t)f->d[5]);
            f->x = shot.draw_range != 1;
        } else {
            xtr_callback_word(&f->d[2], shot.waypoint);
        }
        if (item == 12) xtr_callback_test(f, 16, shot.waypoint);
        else finish_track_or_arena(f, shot.race_mode, shot.speed);
        break;
    case 1: finish_track_or_arena(f, shot.race_mode, shot.speed); break;
    default: return false;
    }
    return true;
}

static bool fire_homing(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrHomingItem item;
    if (!xtr_fire_homing_item(m, f->a[4], &item)) return false;
    xtr_callback_word(&f->d[6], 3);
    apply_launch(f, m, item.launch);
    f->pc = XTR_DRIVE_HEADING;
    if (item.launch.full) return true;
    apply_allocation(f, m, item.allocation);
    f->a[5] = f->d[5] = item.target;
    if (item.race_mode & 0x8000u) {
        f->d[4] = item.nearest_squared;
        f->d[2] = item.last_x_squared;
        xtr_callback_word(&f->d[6], UINT16_MAX);
    } else {
        f->a[2] = 0x8e1efa;
    }
    xtr_callback_word(&f->d[4], (uint16_t)item.half_x);
    f->d[1] = item.launch.z;
    f->d[3] = (item.dz << 16) | (uint16_t)item.half_z;
    xtr_callback_word(&f->d[2], (uint16_t)item.half_z);
    f->x = (item.dz & 0x10000u) != 0;
    if (!item.half_z) {
        f->d[0] = (item.dx << 16) | item.heading;
    } else if (!item.half_x) {
        f->d[0] = item.heading;
    } else {
        const XtrBearingLookup lookup = item.lookup;
        f->a[0] = m.angles + (uint32_t)lookup.offset;
        f->d[0] = (lookup.scaled_sample & 0xffff0000u) | item.heading;
        f->d[1] = lookup.leading_zeros;
        f->d[2] = lookup.shift;
        xtr_callback_word(&f->d[3], lookup.quadrant);
        const uint16_t sector = (uint16_t)lookup.scaled_sample >> 5;
        xtr_callback_sum(f, 16, lookup.quadrant, lookup.add_angle ? sector : (uint16_t)(0u - sector), false);
    }
    finish_track_or_arena(f, item.race_mode, item.speed);
    return true;
}

static void apply_detonation(XtrCallbackState *f, XtrEffectMemory m, const XtrPlantedItem *item)
{
    f->a[2] = item->slot;
    f->a[1] = item->release.sprite;
    f->x = item->release.previous_last == 0;
    if (item->placed) {
        apply_launch(f, m, item->completed);
        apply_allocation(f, m, item->allocation);
        if (item->placed > 1) {
            const uint16_t offset = (uint16_t)(item->placed == 2 || item->placed == 5 ? 22 : -22);
            xtr_callback_sum(f, 16, item->release.position, offset, false);
        }
        xtr_callback_test(f, 32, item->placed == 1 ? 0x9078f8 : 0x908556);
    }
    if (item->refused) apply_launch(f, m, item->launch);
}

static bool planted_item(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrPlantedItem item;
    if (!xtr_tick_planted_item(m, f->a[4], (uint16_t)f->d[6], &item)) return false;
    f->pc = XTR_DRIVE_HEADING;
    f->d[0] = xtr_callback_sum(f, 32, item.previous, 1, false);
    xtr_callback_compare(f, 32, f->d[0], item.field);
    if (item.triggered) apply_detonation(f, m, &item);
    return true;
}

bool xtr_weapon_clear_recovery(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrRecoveryItem recovery;
    if (!xtr_clear_recovery_item(m, f->a[4], (uint16_t)f->d[6], &recovery)) return false;
    xtr_callback_word(&f->d[0], recovery.item);
    switch (recovery.item) {
    case 0xffef: {
        /* Forced detonation saves launch scratch, but not condition flags. */
        XtrCallbackState effect = *f;
        apply_detonation(&effect, m, &recovery.explosion);
        xtr_callback_set_flags(f, xtr_callback_flags(&effect));
        break;
    }
    case 0xfff2: xtr_callback_test(f, 16, UINT16_MAX); break;
    case 0xfffa: case 0xfffb:
        f->d[0] = recovery.handling_offset;
        xtr_callback_test(f, 16, recovery.handling);
        break;
    default: xtr_callback_compare(f, 16, recovery.item, 0xfffb); break;
    }
    return true;
}

static bool timed_item(XtrCallbackState *f, XtrEffectMemory m, uint16_t item)
{
    XtrTimedItem effect;
    xtr_callback_word(&f->d[6], item);
    if (!xtr_start_timed_item(m, f->a[4], f->a[5], (uint16_t)f->d[5], item, &effect)) return false;
    apply_allocation(f, m, effect.allocation);
    if (item == 6) xtr_callback_test(f, 16, effect.speed);
    else if (item == 5) xtr_callback_test(f, 32, effect.field);
    else xtr_callback_sum(f, 32, effect.field, 20, true);
    f->pc = XTR_DRIVE_HEADING;
    return true;
}

static void jump_tick(XtrCallbackState *f, XtrEffectMemory m)
{
    const XtrItemMotion motion = xtr_tick_item_jump(m, f->a[4]);
    f->d[0] = xtr_callback_sum(f, 32, motion.previous, 1, false);
    xtr_callback_compare(f, 32, f->d[0], motion.field);
    f->pc = XTR_DRIVE_HEADING;
    if (motion.step != XTR_ITEM_MOTION_STEERING) {
        f->pc = XTR_DRIVE_MOTION;
        if (motion.step == XTR_ITEM_MOTION_KEEP_DELTA) xtr_callback_compare(f, 16, 12, 12);
        else {
            f->d[0] = 0;
            xtr_callback_test(f, 32, 0);
        }
    }
}

static void held_marker(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t previous = xtr_start_held_marker(m, f->a[4]);
    if (previous & 0x8000u) xtr_callback_word(&f->d[0], previous);
    else {
        f->d[0] = 0xe2u * previous;
        f->a[2] = 0x8e16da + xtr_ram_word_index((uint16_t)f->d[0]);
    }
    xtr_callback_word(&f->d[0], xtr_ram_read16(m, 0x903b1a));
    xtr_callback_test(f, 16, 0xfff2);
    f->pc = XTR_DRIVE_HEADING;
}

bool xtr_weapon_step(XtrCallbackState *f, XtrEffectMemory m, uint32_t entry)
{
    switch (entry) {
    case XTR_WEAPON_VOLLEY: return fire_volley(f, m, 7);
    case XTR_WEAPON_SPREAD: return fire_volley(f, m, 16);
    case XTR_WEAPON_BALLISTIC: return fire_volley(f, m, 19);
    case XTR_WEAPON_REPEAT: return fire_volley(f, m, 20);
    case 0x91597a: case 0x915ae6: case 0x9156e6: case 0x915b86:
    case 0x915bc0: case 0x91576a: case 0x9158f6: case 0x915df8:
        return fire_single_item(f, m, (uint16_t)f->d[3]);
    case XTR_WEAPON_HOMING: return fire_homing(f, m);
    case XTR_WEAPON_PLANTED: return planted_item(f, m);
    case XTR_WEAPON_SHIELD: return timed_item(f, m, 5);
    case XTR_WEAPON_BOOST: return timed_item(f, m, 6);
    case XTR_WEAPON_CAMOUFLAGE: return timed_item(f, m, 8);
    case XTR_WEAPON_JUMP:
        xtr_start_item_jump(m, f->a[4]);
        f->d[0] = 0;
        xtr_callback_test(f, 32, 0);
        f->pc = XTR_DRIVE_MOTION;
        return true;
    case XTR_WEAPON_JUMP_TICK: jump_tick(f, m); return true;
    case XTR_WEAPON_STEERING_MARKER: held_marker(f, m); return true;
    default: return false;
    }
}
