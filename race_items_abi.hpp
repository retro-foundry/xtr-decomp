#pragma once

#include "race_items.h"
#include "race_projectile_abi.hpp"

namespace xtr {
constexpr u32 item_steering = 0x9162d8, item_forced_motion = 0x91633e;

inline void item_draw_registers(CallbackFrame& cpu, const XtrItemSelection& selection) {
    cpu.a[2] = selection.table;
    cpu.d[3] = selection.item;
    cpu.d[4] = abi::sign_extend_16(cpu.d[4]);
    cpu.d[5] = abi::sign_extend_16(cpu.d[5]);
    cpu.x = 1; // The final shift of the range-39 random draw.
}

inline bool collect_surface_pickup(CallbackFrame& cpu, XtrEffectMemory memory, XtrSurfacePickup* result = nullptr) {
    XtrSurfacePickup pickup{};
    if (!xtr_collect_surface_pickup(memory, cpu.a[4], cpu.d[0], cpu.d[1], &pickup)) return false;
    if (pickup.step == XTR_PICKUP_MISSING) {
        cpu.a[3] = pickup.cell;
        cpu.d[2] = (cpu.d[0] << 16) | (cpu.d[0] >> 23);
        cpu.d[3] = pickup.previous_tile;
        cpu.x = (cpu.d[1] >> 31) != 0;
    } else if (pickup.step == XTR_PICKUP_COLLECTED) {
        cpu.a[3] = pickup.cell;
        cpu.d[2] = cpu.d[0];
        item_draw_registers(cpu, pickup.selection);
    }
    sem::logic_flags16(cpu, 1);
    cpu.pc = 0x916e5e;
    if (result) *result = pickup;
    return true;
}

inline bool tick_race_item(CallbackFrame& cpu, XtrEffectMemory memory, bool forced) {
    XtrItemSelection selection{};
    if (!xtr_tick_race_item(memory, cpu.a[4], forced, static_cast<abi::u8>(cpu.d[6]), &selection))
        return false;
    if (forced) cpu.d[0] = 0;
    effect_word(cpu.d[forced ? 1 : 3], selection.state);
    cpu.pc = selection.dispatch ? selection.dispatch : forced ? item_forced_motion : item_steering;
    switch (selection.step) {
    case XTR_ITEM_PASS:
        if (forced) sem::cmp<16>(cpu, selection.state, 22);
        else sem::logic_flags16(cpu, selection.state);
        break;
    case XTR_ITEM_BUTTON:
        cpu.d[6] &= 0xffffff30u;
        sem::logic_flags<8>(cpu, cpu.d[6]);
        break;
    case XTR_ITEM_BLINK: case XTR_ITEM_CLEAR: case XTR_ITEM_WAIT:
        sem::sub<16>(cpu, selection.timer, 1);
        if (selection.step == XTR_ITEM_CLEAR) sem::logic_flags16(cpu, 0);
        break;
    case XTR_ITEM_ROLL: case XTR_ITEM_STAGE: case XTR_ITEM_HELD:
        item_draw_registers(cpu, selection);
        if (!forced) cpu.d[0] = selection.rolls;
        sem::sub<16>(cpu, selection.rolls, 1);
        if (selection.step == XTR_ITEM_STAGE) sem::logic_flags16(cpu, selection.item);
        if (selection.step == XTR_ITEM_HELD) sem::logic_flags<8>(cpu, 0);
        break;
    default:
        return false;
    }
    return true;
}

inline bool redraw_race_item(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrItemSelection selection{};
    if (!xtr_redraw_race_item(memory, cpu.a[4], &selection)) return false;
    item_draw_registers(cpu, selection);
    cpu.d[0] = selection.draw;
    sem::logic_flags16(cpu, selection.item);
    cpu.pc = selection.dispatch;
    return true;
}

inline bool fire_item_volley(CallbackFrame& cpu, XtrEffectMemory memory, unsigned item) {
    XtrItemVolley volley{};
    if (!xtr_fire_item_volley(memory, cpu.a[4], item, &volley)) return false;
    cpu.pc = item_steering;
    if (item == 20) {
        cpu.d[0] = sem::sub<32>(cpu, volley.field, volley.last_shot);
        sem::cmp<32>(cpu, cpu.d[0], 50);
        if (!volley.fired && !volley.refused) return true;
    }
    effect_word(cpu.d[6], item == 19 ? 13 : 7);
    if (volley.fired) {
        apply_projectile_launch(cpu, memory, volley.completed);
        apply_projectile_allocation(cpu, memory, volley.allocation);
        if (item == 19) {
            effect_word(cpu.d[5], volley.shot_speed);
            sem::add<16>(cpu, static_cast<u16>(volley.shot_speed - 25), 25);
            sem::logic_flags16(cpu, volley.shot_speed);
        } else {
            sem::logic_flags<32>(cpu, 0x90756a);
        }
        if (volley.heading_offset) {
            const auto turned = sem::sub<16>(cpu, volley.heading_before, volley.heading_offset);
            if (volley.wrapped) sem::add<16>(cpu, turned, 720);
        }
    }
    if (volley.refused) apply_projectile_launch(cpu, memory, volley.launch);
    return true;
}

inline bool fire_single_item(CallbackFrame& cpu, XtrEffectMemory memory, unsigned item) {
    XtrSingleItem shot{};
    if (!xtr_fire_single_item(memory, cpu.a[4], item, &shot)) return false;
    effect_word(cpu.d[6], static_cast<u16>(item));
    apply_projectile_launch(cpu, memory, shot.launch);
    cpu.pc = item_steering;
    if (shot.launch.full) return true;

    if (shot.allocation.slot) apply_projectile_allocation(cpu, memory, shot.allocation);
    switch (item) {
    case 9:
        cpu.x = 1; // Two item-ID negations, with no projectile allocation after them.
        [[fallthrough]];
    case 17:
        sem::logic_flags<32>(cpu, shot.art);
        break;
    case 4: case 15: {
        effect_word(cpu.d[5], shot.shot_speed);
        const auto turned = sem::sub<16>(cpu, shot.launch.heading, 360);
        if (turned & 0x8000u) sem::add<16>(cpu, turned, 720);
        break;
    }
    case 13:
        effect_word(cpu.d[5], shot.shot_speed);
        sem::add<16>(cpu, static_cast<u16>(shot.shot_speed - 25), 25);
        sem::logic_flags16(cpu, shot.shot_speed);
        break;
    case 2: case 12:
        if (shot.race_mode & 0x8000u) {
            cpu.d[0] = shot.waypoint;
            cpu.d[4] = abi::sign_extend_16(cpu.d[4]);
            cpu.d[5] = abi::sign_extend_16(cpu.d[5]);
            cpu.x = shot.draw_range != 1;
        } else {
            effect_word(cpu.d[2], shot.waypoint);
        }
        if (item == 12) {
            sem::logic_flags16(cpu, shot.waypoint);
            break;
        }
        [[fallthrough]];
    case 1:
        if (shot.race_mode & 0x8000u) sem::sub<16>(cpu, shot.speed, 3040);
        else sem::logic_flags16(cpu, shot.race_mode);
        break;
    default:
        return false;
    }
    return true;
}

inline bool fire_homing_item(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrHomingItem item{};
    if (!xtr_fire_homing_item(memory, cpu.a[4], &item)) return false;
    effect_word(cpu.d[6], 3);
    apply_projectile_launch(cpu, memory, item.launch);
    cpu.pc = item_steering;
    if (item.launch.full) return true;
    apply_projectile_allocation(cpu, memory, item.allocation);
    cpu.a[5] = cpu.d[5] = item.target;
    const bool arena = (item.race_mode & 0x8000u) != 0;
    if (arena) {
        cpu.d[4] = item.nearest_squared;
        cpu.d[2] = item.last_x_squared;
        effect_word(cpu.d[6], 0xffff);
    } else {
        cpu.a[2] = 0x8e1efa;
    }
    effect_word(cpu.d[4], static_cast<u16>(item.half_x));
    cpu.d[1] = item.launch.z;
    cpu.d[3] = (item.dz << 16) | static_cast<u16>(item.half_z);
    effect_word(cpu.d[2], static_cast<u16>(item.half_z));
    cpu.x = (item.dz & 0x10000u) != 0;
    if (!item.half_z) {
        cpu.d[0] = (item.dx << 16) | item.heading;
    } else if (!item.half_x) {
        cpu.d[0] = item.heading;
    } else {
        const auto& lookup = item.lookup;
        cpu.a[0] = memory.angles + static_cast<u32>(lookup.offset);
        cpu.d[0] = (lookup.scaled_sample & 0xffff0000u) | item.heading;
        cpu.d[1] = lookup.leading_zeros;
        cpu.d[2] = lookup.shift;
        effect_word(cpu.d[3], lookup.quadrant);
        const auto sector = static_cast<u16>(lookup.scaled_sample) >> 5;
        sem::add<16>(cpu, lookup.quadrant, lookup.add_angle ? sector : static_cast<u16>(0u - sector));
    }
    if (arena) sem::sub<16>(cpu, item.speed, 3040);
    else sem::logic_flags16(cpu, item.race_mode);
    return true;
}

inline void apply_planted_explosion(CallbackFrame& cpu, XtrEffectMemory memory, const XtrPlantedItem& item) {
    cpu.a[2] = item.slot;
    cpu.a[1] = item.release.sprite;
    cpu.x = item.release.previous_last == 0;
    if (item.placed) {
        apply_projectile_launch(cpu, memory, item.completed);
        apply_projectile_allocation(cpu, memory, item.allocation);
        if (item.placed > 1) {
            const int z_offset = item.placed == 2 || item.placed == 5 ? 22 : -22;
            sem::add<16>(cpu, static_cast<u16>(item.release.position), static_cast<u16>(z_offset));
        }
        sem::logic_flags<32>(cpu, item.placed == 1 ? 0x9078f8 : 0x908556);
    }
    if (item.refused) apply_projectile_launch(cpu, memory, item.launch);
}

inline bool tick_planted_item(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrPlantedItem item{};
    if (!xtr_tick_planted_item(memory, cpu.a[4], static_cast<u16>(cpu.d[6]), &item)) return false;
    cpu.pc = item_steering;
    cpu.d[0] = sem::add<32>(cpu, item.previous, 1);
    sem::cmp<32>(cpu, cpu.d[0], item.field);
    if (item.triggered) apply_planted_explosion(cpu, memory, item);
    return true;
}

inline bool clear_recovery_item(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrRecoveryItem recovery{};
    if (!xtr_clear_recovery_item(memory, cpu.a[4], static_cast<u16>(cpu.d[6]), &recovery)) return false;
    effect_word(cpu.d[0], recovery.item);
    switch (recovery.item) {
    case 0xffef: {
        // Forced detonation saves the launch scratch registers, but not CCR.
        auto effect = cpu;
        apply_planted_explosion(effect, memory, recovery.explosion);
        cpu.set_ccr(effect.ccr());
        break;
    }
    case 0xfff2: sem::logic_flags16(cpu, 0xffff); break;
    case 0xfffa: case 0xfffb:
        cpu.d[0] = recovery.handling_offset;
        sem::logic_flags16(cpu, recovery.handling);
        break;
    default: sem::cmp<16>(cpu, recovery.item, 0xfffb); break;
    }
    return true;
}

inline bool start_timed_item(CallbackFrame& cpu, XtrEffectMemory memory, unsigned item) {
    XtrTimedItem effect{};
    effect_word(cpu.d[6], static_cast<u16>(item));
    if (!xtr_start_timed_item(memory, cpu.a[4], cpu.a[5], static_cast<u16>(cpu.d[5]), item, &effect))
        return false;
    apply_projectile_allocation(cpu, memory, effect.allocation);
    if (item == 6) sem::logic_flags16(cpu, effect.speed);
    else if (item == 5) sem::logic_flags<32>(cpu, effect.field);
    else sem::sub<32>(cpu, effect.field, 20);
    cpu.pc = item_steering;
    return true;
}

inline void start_item_jump(CallbackFrame& cpu, XtrEffectMemory memory) {
    xtr_start_item_jump(memory, cpu.a[4]);
    cpu.d[0] = 0;
    sem::logic_flags<32>(cpu, 0);
    cpu.pc = item_forced_motion;
}

inline void tick_item_jump(CallbackFrame& cpu, XtrEffectMemory memory) {
    const auto motion = xtr_tick_item_jump(memory, cpu.a[4]);
    cpu.d[0] = sem::add<32>(cpu, motion.previous, 1);
    sem::cmp<32>(cpu, cpu.d[0], motion.field);
    cpu.pc = item_steering;
    if (motion.step != XTR_ITEM_MOTION_STEERING) {
        cpu.pc = item_forced_motion;
        if (motion.step == XTR_ITEM_MOTION_KEEP_DELTA) sem::cmp<16>(cpu, 12, 12);
        else {
            cpu.d[0] = 0;
            sem::logic_flags<32>(cpu, 0);
        }
    }
}

inline void start_held_marker(CallbackFrame& cpu, XtrEffectMemory memory) {
    const auto previous = xtr_start_held_marker(memory, cpu.a[4]);
    if (previous & 0x8000u) effect_word(cpu.d[0], previous);
    else {
        cpu.d[0] = 0xe2u * previous;
        cpu.a[2] = 0x8e16da + abi::sign_extend_16(cpu.d[0]);
    }
    const auto* owner = memory.memory(memory.context, 0x903b1a, 2);
    effect_word(cpu.d[0], static_cast<u16>(u16(owner[0]) << 8 | owner[1]));
    sem::logic_flags16(cpu, 0xfff2);
    cpu.pc = item_steering;
}
}
