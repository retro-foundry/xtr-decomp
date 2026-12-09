#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_hud.h"

namespace xtr {
constexpr arecomp::u32 race_hud_entry = 0x91ddf2;
constexpr arecomp::u32 race_best_lap_strip_entry = 0x917fde;

inline bool update_best_lap_strip(arecomp::M68kState& cpu, XtrEffectMemory memory) {
    XtrBestLapStrip strip;
    if (!xtr_update_best_lap_strip(memory, &strip)) return false;
    cpu.a[5] = strip.end;
    cpu.a[2] = strip.last_source;
    cpu.a[1] = strip.last_destination;
    cpu.d[0] = (strip.arena ? cpu.d[0] & 0xffff0000u : 0u) | strip.last_glyph;
    cpu.d[3] = 0x60;
    cpu.d[4] = 0x640;
    cpu.d[5] |= 0xffffu;
    if (!strip.arena) {
        cpu.a[0] = 0x8e1471;
        cpu.d[6] |= 0xffffu;
        cpu.x = 0;
    }
    arecomp::sem::logic_flags<8>(cpu, strip.last_pixel);
    return true;
}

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
