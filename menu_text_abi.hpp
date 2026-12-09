#pragma once

#include "amiga_recomp/semantics.hpp"
#include "menu_text.h"

namespace xtr {
constexpr arecomp::u32 menu_measure_text = 0x87b546;
constexpr arecomp::u32 menu_center_rows = 0x87b55c;
constexpr arecomp::u32 menu_print_text = 0x87b570;
constexpr arecomp::u32 menu_font_entry = 0x87b5ac;
constexpr arecomp::u32 menu_credits_entry = 0x86f6be;

inline bool measure_menu_text(arecomp::M68kState& cpu, XtrMenuMemory memory) {
    arecomp::u32 length;
    if (!xtr_menu_text_length(memory, cpu.a[0], &length)) return false;
    cpu.d[1] = 32u - length;
    cpu.d[0] = arecomp::sem::lsr<32>(cpu, cpu.d[1], 1);
    return true;
}

inline bool print_menu_text(arecomp::M68kState& cpu, XtrMenuMemory memory, XtrMenuGlyph draw, void* context) {
    using namespace arecomp;
    const auto row = static_cast<u16>(cpu.d[1]);
    XtrMenuText result;
    if (!xtr_menu_write_text(memory, cpu.a[0], static_cast<u16>(cpu.d[0]), row,
                            static_cast<u16>(cpu.d[2]), draw, context, &result))
        return false;
    cpu.d[0] &= 0xffffff00u;
    if (result.drew) {
        cpu.d[1] = (cpu.d[1] & 0xffff0000u) | result.last_column;
        cpu.d[2] = (cpu.d[2] & 0xffff0000u) | row;
        cpu.x = result.last_column == 0xffffu;
    }
    sem::logic_flags8(cpu, 0);
    return true;
}
}
