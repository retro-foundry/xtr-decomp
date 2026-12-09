#pragma once

#include "amiga_recomp/semantics.hpp"
#include "setup_options.h"
#include "frontend_startup.h"

#include <array>

namespace xtr {
inline constexpr std::array<arecomp::u32, XTR_SETUP_OPTIONS> setup_actions{
    0x86eaca, 0x86eaf6, 0x86eb04, 0x86eb3a, 0x86eb7c, 0x86eb8a, 0x86eb98, 0x86eba6, 0x86ebb4
};
inline constexpr std::array<arecomp::u32, XTR_SETUP_OPTIONS> setup_captions{
    0x86ebf6, 0x86ec14, 0x86ec36, 0x86ec86, 0x86ece0, 0x86ed00, 0x86ed22, 0x86ed44, 0x86ed66
};

inline void adjust_setup(arecomp::M68kState& cpu, XtrMenuMemory mem, XtrSetupOption option) {
    using namespace arecomp;
    const auto* a = mem.span(mem.context, 0x876a76, 2);
    const auto step = static_cast<u16>(u16(a[0]) << 8 | a[1]);
    const auto change = xtr_setup_adjust(mem, option, step);
    cpu.a[0] = XTR_BOOT_PREFERENCES;
    if (change.kind == XTR_SETUP_BIT) {
        cpu.z = !change.before;
        return;
    }
    sem::add<16>(cpu, change.before, step);
    if (change.kind == XTR_SETUP_HIGH_LIMIT) sem::sub<16>(cpu, change.after + 1u, 1);
    cpu.d[0] = (cpu.d[0] & 0xffff0000u) | step;
    cpu.d[1] = (cpu.d[1] & 0xffff0000u) | change.after;
    sem::logic_flags16(cpu, change.after);
    // Turning off the Module bit follows setting it, so the final BCLR has Z=0.
    if (option == XTR_SETUP_MODULE && !change.after) cpu.z = 0;
}

inline void read_setup_caption(arecomp::M68kState& cpu, XtrMenuMemory mem, XtrSetupOption option) {
    cpu.a[0] = xtr_setup_caption(mem, option);
    if (option == XTR_SETUP_LAPS)
        cpu.x = *mem.span(mem.context, cpu.a[0] + 1, 1) < '0'; // Carry from the ASCII digit addition.
    // The formatted strings use MOVEM to restore D0, preserving the flags
    // from writing the ending NUL. The other captions use MOVE.L.
    if (option == XTR_SETUP_BANK || option == XTR_SETUP_MODULE) arecomp::sem::logic_flags8(cpu, 0);
    else arecomp::sem::logic_flags32(cpu, cpu.d[0]);
}
}
