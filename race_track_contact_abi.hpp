#pragma once

#include "race_projectile_abi.hpp"
#include "race_track_contact.h"

namespace xtr {
using arecomp::M68kState;
using arecomp::u16;
using arecomp::u32;
constexpr u32 track_contact_start = 0x9141ae, track_contact_resume = 0x914228;
constexpr u32 track_contact_response = 0x914366, track_contact_finished = 0x9145c4;
constexpr u32 track_wall_retry = 0x913a62, track_hold_position = 0x915210;
constexpr u32 track_wreck = 0x91505e, track_return = 0x914a16;

inline XtrTrackContactResult scan_track_contact(M68kState& cpu, XtrEffectMemory memory, unsigned* glances = nullptr) {
    XtrTrackContact scan{
        .probe_x = cpu.d[2], .probe_z = cpu.d[3], .axis_limit = cpu.d[4],
        .distance = cpu.d[5], .radius_squared = cpu.d[6], .art = cpu.a[0],
        .object = cpu.a[1], .definition = cpu.a[2], .reach = cpu.a[3], .x_squared = cpu.a[5],
        .remaining = static_cast<u16>(cpu.d[7]), .condition = cpu.ccr(),
    };
    const auto entry = cpu.pc == track_contact_start ? XTR_TRACK_SCAN_START : XTR_TRACK_SCAN_RESUME;
    const auto result = xtr_scan_track_contact(memory, cpu.a[4], cpu.d[0], cpu.d[1], entry, &scan);
    cpu.d[2] = scan.probe_x;
    cpu.d[3] = scan.probe_z;
    cpu.d[4] = scan.axis_limit;
    cpu.d[5] = scan.distance;
    cpu.d[6] = scan.radius_squared;
    effect_word(cpu.d[7], scan.remaining);
    cpu.a[0] = scan.art;
    cpu.a[1] = scan.object;
    cpu.a[2] = scan.definition;
    cpu.a[3] = scan.reach;
    cpu.a[5] = scan.x_squared;
    cpu.set_ccr(scan.condition);
    if (glances) *glances = scan.glances;
    if (result != XTR_TRACK_UNDERSIDE_CRASH)
        cpu.pc = result == XTR_TRACK_OBJECT_CONTACT ? track_contact_response : track_contact_finished;
    return result;
}

inline bool respond_to_track_contact(M68kState& cpu, XtrEffectMemory memory, XtrTrackResponseKind* observed = nullptr) {
    const auto response = xtr_track_response(memory, cpu.a[1], cpu.a[2], cpu.a[4]);
    if (observed) *observed = response.kind;
    if (response.kind != XTR_TRACK_VALUE) effect_word(cpu.d[2], response.type);

    switch (response.kind) {
    case XTR_TRACK_VALUE:
    case XTR_TRACK_PUSH: {
        cpu.pc = track_contact_resume;
        if (!response.driver) {
            sem::logic_flags16(cpu, response.driver);
            return true;
        }
        if (response.kind == XTR_TRACK_PUSH) {
            bool extend;
            if (!xtr_push_track_sprite(memory, cpu.a[1], cpu.a[2], cpu.a[4], &extend)) return false;
            cpu.x = extend;
            sem::logic_flags<8>(cpu, 10);
            return true;
        }
        xtr_collect_track_value(memory, cpu.a[4], response.value);
        const auto x = cpu.d[0], scratch = cpu.d[2], object = cpu.a[1], x_squared = cpu.a[5];
        cpu.d[5] = response.value;
        if (!break_track_sprite(cpu, memory, false)) return false;
        cpu.d[0] = x;
        cpu.d[2] = scratch;
        cpu.a[1] = object;
        cpu.a[5] = x_squared;
        return true;
    }
    case XTR_TRACK_FADE:
        if (!break_track_sprite(cpu, memory, true)) return false;
        cpu.pc = track_wreck;
        return true;
    case XTR_TRACK_SPIN:
        if (!break_track_sprite(cpu, memory, false)) return false;
        if (xtr_spin_from_track_hit(memory, cpu.a[4])) {
            cpu.d[2] = cpu.d[0];
            cpu.d[4] = arecomp::sign_extend_16(cpu.d[4]);
            cpu.d[5] = arecomp::sign_extend_16(cpu.d[5]);
            cpu.x = 0;
            sem::logic_flags32(cpu, cpu.d[0]);
        } else {
            sem::cmp16(cpu, 0xfffb, 0xfffb);
        }
        cpu.pc = track_return;
        return true;
    case XTR_TRACK_SOLID: {
        if (cpu.a[6] & 0x80000000u) {
            sem::logic_flags32(cpu, cpu.a[6]);
            cpu.pc = track_hold_position;
            return true;
        }
        const auto bounce = xtr_rebound_from_track(memory, cpu.a[4]);
        cpu.d[0] = bounce.x;
        cpu.d[1] = bounce.z;
        cpu.d[2] = bounce.final_z;
        cpu.d[3] = bounce.final_x;
        effect_word(cpu.d[4], bounce.speed_step);
        effect_word(cpu.d[5], bounce.heading);
        effect_word(cpu.d[6], bounce.drift_step);
        cpu.a[0] = memory.vectors;
        cpu.a[6] = 0xffffffffu;
        sem::sub<32>(cpu, bounce.final_z_origin, bounce.final_z);
        cpu.pc = track_wall_retry;
        return true;
    }
    case XTR_TRACK_RESPONSE_COUNT: break;
    }
    return false;
}
}
