#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_control_scan.h"

namespace xtr {
constexpr arecomp::u32 scan_race_controls_entry = 0x911a8a;

inline void sample_race_controls(arecomp::M68kState& cpu, XtrEffectMemory memory, const XtrControlSignals& signals) {
    const auto sample = xtr_sample_race_controls(memory, &signals);
    cpu.a[0] = 0x912e14;
    cpu.a[1] = 0x8dd8dc;
    cpu.d[0] = sample.axis;
    cpu.d[1] = sample.axis_lines;
    cpu.d[2] = sample.axis_down;
    cpu.d[3] = sample.axis_up;
    cpu.d[6] = sample.packed;
    cpu.d[7] |= 0xffffu;
    cpu.x = 0;
    arecomp::sem::logic_flags32(cpu, sample.packed);
}
}
