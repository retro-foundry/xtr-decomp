#pragma once

#include "amiga_recomp/cpu_state.hpp"
#include "race_track_contact.h"

namespace xtr {
using arecomp::M68kState;
using arecomp::u16;
using arecomp::u32;
constexpr u32 track_contact_start = 0x9141ae, track_contact_resume = 0x914228;
constexpr u32 track_contact_response = 0x914366, track_contact_finished = 0x9145c4;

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
    cpu.d[7] = (cpu.d[7] & 0xffff0000u) | scan.remaining;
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
}
