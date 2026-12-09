#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_pause.h"

namespace xtr {
constexpr arecomp::u32 race_pause_stick_entry = 0x8ddd3c;
constexpr arecomp::u32 race_key_entry = 0x911dcc;
constexpr arecomp::u32 pause_open_entry = 0x91d494;
constexpr arecomp::u32 pause_colors_entry = 0x91d5a0;
constexpr arecomp::u32 pause_rebuild_entry = 0x91ae64;

inline void decode_pause_stick(arecomp::M68kState& cpu, arecomp::u16 joystick) {
    cpu.d[0] = xtr_pause_stick(joystick);
    // ADDQ on a vertical branch or the final EOR on a horizontal branch.
    cpu.x = 0;
    arecomp::sem::logic_flags16(cpu, 1);
}

inline arecomp::u32 read_race_key(arecomp::M68kState& cpu, XtrEffectMemory memory, arecomp::u16 joystick, bool fire) {
    const auto key = xtr_poll_race_key(memory, joystick, fire);
    cpu.d[0] = key.raw_key;
    if (key.used_stick) cpu.x = 0;
    if (key.routed) {
        cpu.a[0] = key.target;
        arecomp::sem::logic_flags32(cpu, key.target);
    } else {
        arecomp::sem::logic_flags16(cpu, 0);
    }
    return key.target;
}
}
