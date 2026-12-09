#pragma once

#include "native_callback.hpp"
#include "race_projectile_pool.h"

// Calling convention at the few entry points still used by translated code.
// The lists, motion, and spawn rules live in race_projectile_pool.c.
namespace xtr {
using abi::CallbackFrame;
using abi::u16;
using abi::u32;
namespace sem = abi::sem;

inline void effect_word(u32& reg, u16 value) {
    reg = (reg & 0xffff0000u) | value;
}

inline u32 sprite_position_register(u32 position) {
    return (position << 16) | (position >> 17);
}

inline void apply_projectile_launch(CallbackFrame& cpu, XtrEffectMemory memory, const XtrProjectileLaunch& launch) {
    cpu.a[5] = launch.sprite;
    if (launch.full) {
        effect_word(cpu.d[0], launch.previous_last);
        effect_word(cpu.d[1], 0xffff);
    } else {
        cpu.a[0] = memory.vectors;
        cpu.d[0] = sprite_position_register(launch.x);
        cpu.d[1] = sprite_position_register(launch.z);
        cpu.d[2] = launch.cosine_offset;
        cpu.d[3] = launch.sine_offset;
        effect_word(cpu.d[4], launch.scale);
        effect_word(cpu.d[5], launch.heading);
        cpu.x = (launch.z & 0x10000u) != 0;
    }
    sem::logic_flags16(cpu, cpu.d[1]);
}

inline bool launch_projectile_sprite(CallbackFrame& cpu, XtrEffectMemory memory, bool forward) {
    XtrProjectileLaunch launch{};
    if (!xtr_launch_projectile_sprite(memory, cpu.a[4], forward, &launch)) return false;
    apply_projectile_launch(cpu, memory, launch);
    return true;
}

inline void apply_projectile_allocation(CallbackFrame& cpu, XtrEffectMemory memory,
                                        const XtrProjectileAllocation& allocation) {
    cpu.a[3] = allocation.slot;
    sem::add<16>(cpu, allocation.previous_last, 1);
    const auto* z = memory.memory(memory.context, allocation.slot + 20, 4);
    const u32 position = u32(z[0]) << 24 | u32(z[1]) << 16 | u32(z[2]) << 8 | z[3];
    sem::logic_flags<32>(cpu, position);
}

inline bool allocate_projectile(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrProjectileAllocation allocation{};
    if (!xtr_allocate_projectile(memory, cpu.a[4], cpu.a[5], static_cast<u16>(cpu.d[6]),
                                  static_cast<u16>(cpu.d[5]), &allocation))
        return false;
    apply_projectile_allocation(cpu, memory, allocation);
    return true;
}

inline bool mark_primary_sprite_boundary(CallbackFrame& cpu, XtrEffectMemory memory) {
    bool extend;
    if (!xtr_mark_primary_sprite_boundary(memory, &extend)) return false;
    cpu.x = extend;
    sem::logic_flags16(cpu, 0xffff);
    return true;
}

inline bool land_moving_projectile(CallbackFrame& cpu, XtrEffectMemory memory) {
    const auto* owner = memory.memory(memory.context, cpu.a[2] + 30, 4);
    cpu.a[4] = u32(owner[0]) << 24 | u32(owner[1]) << 16 | u32(owner[2]) << 8 | owner[3];
    XtrProjectileLaunch launch{};
    XtrProjectileAllocation allocation{};
    if (!xtr_land_moving_projectile(memory, cpu.a[2], cpu.a[1], static_cast<u16>(cpu.d[6]), &launch, &allocation))
        return false;
    if (launch.full) cpu.x = false; // The immediately preceding sprite decrement did not borrow.
    apply_projectile_launch(cpu, memory, launch);
    if (!launch.full) {
        apply_projectile_allocation(cpu, memory, allocation);
        sem::logic_flags<32>(cpu, 0x9078f8);
    }
    return true;
}

inline bool spawn_projectile_effect(CallbackFrame& cpu, XtrEffectMemory memory, u32 entry) {
    constexpr u32 position_effect = 0x914eb0;
    XtrEffectSpawn spawn{};
    const bool new_effect = entry == position_effect;
    const bool short_animation = entry == 0x914dda;
    const bool valid = new_effect ? xtr_spawn_track_effect(memory, cpu.d[0], cpu.d[1], cpu.d[3], &spawn) :
                                   xtr_replace_projectile_sprite(memory, cpu.a[1], short_animation, &spawn);
    if (!valid) return false;
    cpu.a[5] = spawn.sprite;
    cpu.a[1] = spawn.controller;
    if (new_effect)
        cpu.d[2] = sprite_position_register(cpu.d[1]);
    else
        effect_word(cpu.d[2], spawn.original_sprite_last == XTR_TRANSIENT_SPRITES - 1 ?
                                 0xffff : spawn.original_sprite_last);
    sem::add<16>(cpu, spawn.previous_controller_last, 1);
    sem::logic_flags16(cpu, new_effect ? 5 : short_animation ? 10 : 8);
    return true;
}

inline bool break_track_sprite(CallbackFrame& cpu, XtrEffectMemory memory, bool fade) {
    XtrTrackDebris debris{};
    if (!xtr_break_track_sprite(memory, cpu.a[1], cpu.a[2], cpu.a[4], fade, &debris)) return false;
    cpu.a[1] = debris.spawn.controller;
    cpu.a[5] = debris.spawn.sprite;
    if (fade) {
        if (debris.below_floor) cpu.d[0] = 0;
        effect_word(cpu.d[0], debris.vertical_or_offset);
        effect_word(cpu.d[2], debris.spawn.original_sprite_last == XTR_TRANSIENT_SPRITES - 1 ?
                                 0xffff : debris.spawn.original_sprite_last);
        sem::add<16>(cpu, debris.spawn.previous_controller_last, 1);
        sem::logic_flags16(cpu, 10);
    } else {
        effect_word(cpu.d[0], debris.vertical_or_offset);
        if (debris.below_floor) cpu.d[2] = 0;
        const auto speed = debris.speed;
        effect_word(cpu.d[2], static_cast<u16>((speed >> 4) | ((speed & 0x8000u) ? 0xf000u : 0u)));
        cpu.x = (speed & 8u) != 0;
        sem::logic_flags16(cpu, 0);
    }
    return true;
}

inline void finish_dust_emission(CallbackFrame& cpu, XtrEffectMemory memory, const XtrTrailEmission& emission,
                                unsigned side_bit) {
    cpu.a[3] = emission.bank;
    if (emission.action == XTR_TRAIL_FULL) {
        effect_word(cpu.d[2], emission.previous_last);
        sem::cmp<16>(cpu, cpu.d[2], 29);
    } else if (emission.action == XTR_TRAIL_SIDE) {
        effect_word(cpu.d[2], static_cast<u16>(side_bit));
        cpu.d[6] = (emission.field >> side_bit) & 1u;
        sem::add<16>(cpu, emission.previous_last, 1);
        sem::logic_flags16(cpu, 0xfffe);
    } else {
        cpu.a[0] = memory.vectors;
        cpu.d[3] = sprite_position_register(emission.x);
        cpu.d[2] = sprite_position_register(emission.z);
        effect_word(cpu.d[6], emission.heading);
        cpu.x = (emission.z & 0x10000u) != 0;
        sem::logic_flags16(cpu, cpu.d[2]);
    }
}

inline bool emit_car_trail(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrTrailEmission emission{};
    if (!xtr_emit_car_trail(memory, cpu.a[4], cpu.d[0], cpu.d[1], &emission)) return false;
    cpu.a[2] = emission.record;
    if (emission.action == XTR_TRAIL_NO_BANK) {
        sem::logic_flags<32>(cpu, 0);
        return true;
    }
    cpu.d[3] = emission.field;
    if (emission.action == XTR_TRAIL_OFF_FIELD) {
        effect_word(cpu.d[2], static_cast<u16>(emission.field & 7u));
        sem::cmp<16>(cpu, cpu.d[2], 4);
    } else {
        finish_dust_emission(cpu, memory, emission, 2);
    }
    return true;
}

inline bool emit_surface_spray(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrSurfaceSpray spray{};
    if (!xtr_emit_surface_spray(memory, cpu.a[4], cpu.a[1], cpu.d[0], cpu.d[1], static_cast<u16>(cpu.d[4]), &spray))
        return false;
    cpu.a[2] = spray.trail.record;
    if (spray.trail.action == XTR_TRAIL_NO_BANK) {
        sem::logic_flags<32>(cpu, 0);
        return true;
    }
    cpu.d[3] = spray.trail.field;
    if (cpu.d[4] & 0x8000u) cpu.x = 1;
    effect_word(cpu.d[7], spray.speed);
    if (spray.read_source) effect_word(cpu.d[6], spray.source);
    switch (spray.gate) {
    case XTR_SPRAY_SPEED_GATE: sem::cmp<16>(cpu, spray.speed, spray.minimum); break;
    case XTR_SPRAY_SLIP_GATE: sem::cmp<16>(cpu, spray.slip, 28); break;
    case XTR_SPRAY_PHASE_GATE:
        effect_word(cpu.d[2], spray.phase);
        sem::cmp<16>(cpu, spray.phase, 1u << spray.side_bit);
        break;
    case XTR_SPRAY_OPEN: finish_dust_emission(cpu, memory, spray.trail, spray.side_bit); break;
    }
    return true;
}

inline bool trigger_car_wreck(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrCarWreck wreck{};
    if (!xtr_trigger_car_wreck(memory, cpu.a[4], &wreck)) return false;
    cpu.a[0] = memory.vectors;
    cpu.d[0] = wreck.x;
    cpu.d[1] = wreck.z;
    if (wreck.suppressed) {
        sem::logic_flags<32>(cpu, wreck.z);
        return true;
    }
    cpu.a[5] = wreck.effect.sprite;
    cpu.a[1] = wreck.effect.controller;
    effect_word(cpu.d[2], wreck.effect.original_sprite_last == XTR_TRANSIENT_SPRITES - 1 ?
                             0xffff : wreck.effect.original_sprite_last);
    cpu.d[3] = (wreck.z << 16) | wreck.art_or_height;
    sem::add<16>(cpu, wreck.effect.previous_controller_last, 1);
    sem::logic_flags16(cpu, 10);
    return true;
}

inline void set_quiet_wreck_mode(CallbackFrame& cpu, XtrEffectMemory memory) {
    xtr_set_quiet_wreck_mode(memory, cpu.a[4]);
    sem::logic_flags<32>(cpu, 0);
}

inline void clear_car_collision_motion(CallbackFrame& cpu, XtrEffectMemory memory) {
    cpu.a[0] = memory.vectors;
    xtr_clear_car_collision_motion(memory, cpu.a[4], &cpu.d[0], &cpu.d[1]);
    sem::logic_flags<32>(cpu, 0);
}
}
