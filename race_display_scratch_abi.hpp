#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_display_scratch.h"

namespace xtr {
constexpr arecomp::u32 build_display_scratch_entry = 0x91a91a;
constexpr arecomp::u32 fill_gradient_scratch_entry = 0x91aa58;

inline bool build_display_scratch(arecomp::M68kState& cpu, XtrEffectMemory memory) {
    XtrDisplayScratch out;
    if (!xtr_build_display_scratch(memory, cpu.a[2], cpu.a[3], &out)) return false;
    cpu.a[0] = out.tail_source;
    cpu.a[1] = out.tail_end;
    cpu.a[2] = out.sprite_buffer;
    cpu.d[0] = (cpu.a[3] & 0xffff0000u) | out.rows;
    cpu.d[1] = out.plane_span;
    cpu.d[2] = out.top;
    cpu.d[3] = out.rows;
    cpu.d[7] = 0xffff;
    cpu.x = out.extend;
    arecomp::sem::logic_flags32(cpu, out.last_word);
    return true;
}

inline bool fill_gradient_scratch(arecomp::M68kState& cpu, XtrEffectMemory memory) {
    XtrGradientScratch out;
    if (!xtr_fill_gradient_scratch(memory, &out)) return false;
    cpu.a[0] = out.end;
    cpu.a[1] = out.sky_end;
    cpu.a[2] = out.ground_end;
    cpu.d[0] = out.last_red_high;
    cpu.d[1] = out.last_red_low;
    cpu.d[2] = out.last_color_low;
    cpu.d[5] = out.stride;
    cpu.d[6] = out.long_counter ? out.row_counter : (cpu.d[6] & 0xffff0000u) | out.row_counter;
    cpu.d[7] |= 0xffffu;
    cpu.x = 0;
    arecomp::sem::logic_flags32(cpu, out.flag_value);
    return true;
}
}
