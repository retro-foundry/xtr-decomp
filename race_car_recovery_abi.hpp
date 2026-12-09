#pragma once

#include "race_car_recovery.h"
#include "race_car_motion_abi.hpp"

namespace xtr {
constexpr u32 recovery_rise = 0x9163d2, recovery_begin = 0x9163e8, recovery_item_cleared = 0x9163ec;
constexpr u32 recovery_travel = 0x9164a4, recovery_drop = 0x916524, recovery_wait = 0x916638;
constexpr u32 recovery_hazard = 0x9166b0, recovery_delay = 0x9166f4, recovery_driver_tail = 0x916ef6;

inline void update_recovery_hold(M68kState& cpu, XtrEffectMemory memory) {
    const auto mode = cpu.pc == recovery_rise ? XTR_RECOVERY_RISE :
                      cpu.pc == recovery_wait ? XTR_RECOVERY_WAIT : XTR_RECOVERY_DELAY;
    const auto hold = xtr_tick_recovery_hold(memory, cpu.a[4], mode);
    if (mode == XTR_RECOVERY_RISE) {
        effect_word(cpu.d[4], sem::add<16>(cpu, hold.before, 10));
        sem::cmp<16>(cpu, hold.next, 700);
        if (!hold.depart) sem::logic_flags16(cpu, hold.next);
    } else {
        sem::sub<16>(cpu, hold.before, 1);
        if (hold.reloaded) sem::logic_flags16(cpu, hold.reloaded);
        else if (mode == XTR_RECOVERY_WAIT && hold.depart) sem::logic_flags16(cpu, hold.phase);
    }
    cpu.pc = hold.depart ? recovery_begin : recovery_driver_tail;
}

inline bool update_hazard_recovery(M68kState& cpu, XtrEffectMemory memory) {
    const auto tick = xtr_tick_hazard_clock(memory, cpu.a[4]);
    effect_word(cpu.d[4], sem::sub<16>(cpu, tick.before, 1));
    if (tick.effect == XTR_HAZARD_BURST) {
        cpu.d[3] = tick.art;
        sem::logic_flags32(cpu, tick.art);
        if (!spawn_projectile_effect(cpu, memory, 0x914eb0)) return false;
    } else if (tick.effect == XTR_HAZARD_TRAIL) {
        sem::cmp<16>(cpu, tick.next, 0xffd8);
        if (!emit_car_trail(cpu, memory)) return false;
    }
    sem::cmp<16>(cpu, tick.next, 0xff9c);
    if (tick.depart) {
        cpu.pc = recovery_begin;
    } else {
        xtr_apply_hazard_height(memory, cpu.a[4], tick.next);
        effect_word(cpu.d[4], static_cast<u16>((tick.next >> 1) | (tick.next & 0x8000u)));
        cpu.x = (tick.next & 1u) != 0;
        sem::logic_flags16(cpu, cpu.d[4]);
        cpu.pc = recovery_driver_tail;
    }
    return true;
}

inline void update_return_travel(M68kState& cpu, XtrEffectMemory memory) {
    const auto travel = xtr_tick_return_travel(memory, cpu.a[4]);
    cpu.a[0] = travel.vector_table;
    cpu.d[0] = travel.z_vector;
    cpu.d[1] = travel.x_vector;
    cpu.d[2] = travel.rear_x;
    cpu.d[3] = travel.rear_z;
    sem::sub<16>(cpu, travel.old_ticks, 1);
    if (travel.old_ticks == 1) sem::logic_flags32(cpu, travel.field);
    cpu.pc = travel.old_ticks == 1 ? recovery_drop : recovery_driver_tail;
}

inline void begin_track_return(M68kState& cpu, XtrEffectMemory memory) {
    const auto plan = xtr_start_car_return(memory, cpu.a[4]);
    cpu.d[4] = plan.angle_division;
    if (plan.arena) cpu.d[5] = arecomp::sign_extend_16(cpu.d[5]);
    update_return_travel(cpu, memory);
}

inline bool update_return_drop(M68kState& cpu, XtrEffectMemory memory) {
    XtrReturnDrop drop{};
    if (!xtr_tick_return_drop(memory, cpu.a[4], cpu.a[5], &drop)) return false;
    cpu.pc = recovery_driver_tail;
    effect_word(cpu.d[4], drop.before);
    if (drop.scanned) {
        cpu.a[1] = drop.peer;
        effect_word(cpu.d[3], drop.checkpoint);
        effect_word(cpu.d[5], drop.remaining);
    }
    switch (drop.step) {
    case XTR_DROP_HOLD:
        sem::sub<16>(cpu, drop.before, 1);
        sem::cmp<16>(cpu, drop.before - 1u, 0x1900);
        break;
    case XTR_DROP_BLOCKED:
        cpu.x = 0;
        sem::cmp<16>(cpu, drop.checkpoint, drop.checkpoint);
        break;
    case XTR_DROP_FALL:
        effect_word(cpu.d[4], drop.height >> 7);
        sem::add<16>(cpu, drop.velocity, 0xffdb);
        break;
    case XTR_DROP_LAND:
        effect_word(cpu.d[4], drop.height);
        cpu.a[1] = drop.peer;
        effect_word(cpu.d[3], drop.checkpoint);
        effect_word(cpu.d[5], drop.remaining);
        cpu.d[2] = drop.best_age;
        cpu.x = 0;
        if (drop.found_age) {
            cpu.d[4] = drop.last_age;
            cpu.x = drop.timestamp < drop.timestamp - drop.last_age;
        }
        sem::cmp<32>(cpu, drop.best_age, 0x7fffffffu);
        if (drop.raised_peer) {
            cpu.a[0] = drop.raised_peer;
            sem::add<16>(cpu, drop.raised_peer_height, 85);
        }
        cpu.pc = car_land_bounce;
        break;
    }
    return true;
}
}
