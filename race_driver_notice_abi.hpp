#pragma once

#include "race_driver_notice.h"
#include "race_projectile_abi.hpp"

namespace xtr {
constexpr u32 wrong_way_entry = 0x916ef6;

inline bool update_wrong_way(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrWrongWayStep step{};
    if (!xtr_tick_wrong_way(memory, cpu.a[4], cpu.x != 0, &step)) return false;
    if (step.checked_heading) {
        effect_word(cpu.d[0], step.heading_gap);
        effect_word(cpu.d[1], step.gate_offset);
        cpu.a[0] = step.gate_table;
    }
    if (step.prepared_notice) {
        effect_word(cpu.d[4], XTR_WRONG_WAY_NOTICE);
        effect_word(cpu.d[5], XTR_WRONG_WAY_TEXT);
        effect_word(cpu.d[6], XTR_WRONG_WAY_ROWS);
        effect_word(cpu.d[7], step.player);
    }
    cpu.x = step.extend;
    switch (step.condition) {
    case XTR_NOTICE_TEST_WORD: sem::logic_flags16(cpu, step.left); break;
    case XTR_NOTICE_COMPARE_WORD: sem::cmp<16>(cpu, step.left, step.right); break;
    case XTR_NOTICE_COMPARE_LONG: sem::cmp<32>(cpu, step.left, step.right); break;
    case XTR_NOTICE_SUBTRACT_WORD: sem::sub<16>(cpu, step.left, step.right); break;
    }
    cpu.pc = 0x91703a;
    return true;
}
}
