#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_hud.h"

namespace xtr {
constexpr arecomp::u32 race_hud_entry = 0x91ddf2;

inline bool update_race_hud(arecomp::M68kState& cpu, XtrEffectMemory memory) {
    XtrHudUpdate update;
    if (!xtr_update_race_hud(memory, &update)) return false;
    // The two callers treat the glyph routines' working registers as scratch.
    // Keep the roster loop's exit values, the arena A6 reset and the final CLR flags.
    cpu.a[4] = update.next_car;
    if (update.arena) cpu.a[6] = 0xdff000;
    cpu.d[6] = update.car_count;
    cpu.d[7] |= 0xffffu;
    cpu.x = 0;
    arecomp::sem::logic_flags16(cpu, 0);
    return true;
}
}
