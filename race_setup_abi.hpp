#pragma once

#include "amiga_recomp/runtime.hpp"
#include "amiga_recomp/semantics.hpp"
#include "race_lifecycle.h"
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

template<class ClearKeyboard>
void handoff_race_display(arecomp::Runtime& runtime, arecomp::M68kState& cpu, bool resume,
                          ClearKeyboard clear_keyboard) {
    using namespace arecomp;
    constexpr u32 ownership = 0x8dce9a;
    const auto before = runtime.read16(ownership);
    const auto after = xtr_race_display_handoff(before, resume);
    if (resume) sem::logic_flags16(cpu, before);
    else sem::cmp<16>(cpu, before, 1);
    if (after == before) return;
    runtime.write16(ownership, after);
    if (resume) clear_keyboard();
    else sem::logic_flags16(cpu, 0);
}

template<class Handoff, class Query>
void bind_race_art(arecomp::M68kState& cpu, XtrEffectMemory memory, arecomp::u32 exec,
                   Handoff handoff, Query query) {
    using namespace arecomp;
    const auto sync = [&](bool resume) {
        cpu.d[0] = 1;
        sem::logic_flags32(cpu, 1);
        handoff(resume);
    };
    sync(false);
    xtr_bind_race_sprite_banks(memory);
    cpu.a[0] = 0x900f34 + 24 * 4;
    cpu.a[1] = 0x900f94 + 24 * 0x82;
    cpu.d[7] |= 0xffffu;
    cpu.a[6] = 0xdff000;
    sync(true);
    xtr_select_race_memory_profile(memory, 0);
    sync(false);
    cpu.d[1] = 0x20004;
    sem::logic_flags32(cpu, cpu.d[1]);
    cpu.a[6] = exec;
    query(exec - 0xd8);
    const auto available = cpu.d[0];
    sync(true);
    cpu.d[0] = available;
    sem::cmp<32>(cpu, available, 0x2ee00);
    if (xtr_select_race_memory_profile(memory, available))
        sem::logic_flags16(cpu, 0xffff);
}
}
