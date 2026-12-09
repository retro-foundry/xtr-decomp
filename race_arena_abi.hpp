#pragma once

#include "race_arena.h"
#include "race_projectile_abi.hpp"

namespace xtr {
inline bool clear_race_notice_strip(M68kState& cpu, XtrEffectMemory memory) {
    if (!xtr_clear_race_notice_strip(memory, static_cast<u16>(cpu.d[7]))) return false;
    cpu.x = 0; // Rows minus two cannot borrow for a live strip.
    sem::logic_flags32(cpu, 0);
    return true;
}

inline bool update_race_edge_markers(M68kState& cpu, XtrEffectMemory memory) {
    XtrRaceEdges edges{};
    if (!xtr_update_race_edge_markers(memory, static_cast<u16>(cpu.d[4]), &edges))
        return false;
    cpu.a[1] = edges.first;
    cpu.a[2] = edges.second;
    cpu.a[5] = edges.marker_cursor;
    cpu.d[0] = edges.stride;
    effect_word(cpu.d[1], edges.offset);
    effect_word(cpu.d[4], edges.marker_word);
    effect_word(cpu.d[7], 0xffff);
    cpu.x = edges.extend;
    sem::logic_flags<8>(cpu, edges.marker_word);
    return true;
}

inline bool finish_arena(M68kState& cpu, XtrEffectMemory memory, bool& completed) {
    XtrArenaFinish finish{};
    if (!xtr_finish_arena(memory, &finish)) return false;
    completed = finish.finished;
    if (finish.finished) cpu.x = finish.extend;
    sem::logic_flags16(cpu, finish.previous_state);
    return true;
}
}
