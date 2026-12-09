#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_setup.h"

namespace xtr {
constexpr arecomp::u32 race_art_setup_entry = 0x91ad0a;
constexpr arecomp::u32 race_defaults_entry = 0x91af10;

inline void seed_race_defaults(arecomp::M68kState& cpu, XtrEffectMemory memory) {
    xtr_seed_race_defaults(memory);
    cpu.a[0] = 0x8e1dea;
    cpu.a[1] = 0x8e16da;
    cpu.d[6] = arecomp::sem::add<32>(cpu, 7, 1);
    cpu.d[7] |= 0xffffu;
}

template<class Call>
void bind_race_art(arecomp::M68kState& cpu, XtrEffectMemory memory, arecomp::u32 exec, Call call) {
    using namespace arecomp;
    const auto sync = [&](u32 pc) {
        cpu.d[0] = 1;
        sem::logic_flags32(cpu, 1);
        call(pc);
    };
    sync(0x8dda60);
    xtr_bind_race_sprite_banks(memory);
    cpu.a[0] = 0x900f34 + 24 * 4;
    cpu.a[1] = 0x900f94 + 24 * 0x82;
    cpu.d[7] |= 0xffffu;
    cpu.a[6] = 0xdff000;
    sync(0x8ddb00);
    xtr_select_race_memory_profile(memory, 0);
    sync(0x8dda60);
    cpu.d[1] = 0x20004;
    sem::logic_flags32(cpu, cpu.d[1]);
    cpu.a[6] = exec;
    call(exec - 0xd8);
    const auto available = cpu.d[0];
    sync(0x8ddb00);
    cpu.d[0] = available;
    sem::cmp<32>(cpu, available, 0x2ee00);
    if (xtr_select_race_memory_profile(memory, available))
        sem::logic_flags16(cpu, 0xffff);
}
}
