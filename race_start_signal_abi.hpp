#pragma once

#include "amiga_recomp/semantics.hpp"
#include "race_start_signal.h"

namespace xtr {
constexpr arecomp::u32 install_start_palette = 0x91c762;
constexpr arecomp::u32 restore_start_palette = 0x91c8ae;
constexpr arecomp::u32 sample_start_grid = 0x91c926;
constexpr arecomp::u32 broadcast_start_cue = 0x91c98a;
constexpr arecomp::u32 show_start_signal = 0x91c9aa;
constexpr arecomp::u32 clear_start_signal = 0x91ca12;

inline bool run_start_signal_action(arecomp::M68kState& cpu, XtrEffectMemory memory) {
    using namespace arecomp;
    const auto entry = cpu.pc;
    if (entry == sample_start_grid) {
        XtrLaunchGrid grid;
        if (!xtr_sample_launch_grid(memory, &grid)) return false;
        cpu.a[4] = grid.car;
        cpu.d[7] = (cpu.d[7] & 0xffff0000u) | grid.remaining;
        if (grid.sampled_human) cpu.d[6] = (cpu.d[6] & 0xffffff00u) | grid.controls;
        cpu.x = 0;
        if (grid.stopped_at_computer) {
            sem::logic_flags16(cpu, 0);
        } else {
            switch (grid.edge) {
            case XTR_LAUNCH_RELEASED: sem::logic_flags16(cpu, 0); break;
            case XTR_LAUNCH_HELD: sem::logic_flags16(cpu, grid.latch); break;
            case XTR_LAUNCH_OUTSIDE_COUNTDOWN: sem::cmp16(cpu, grid.phase, 1); break;
            case XTR_LAUNCH_TOO_EARLY: sem::cmp16(cpu, grid.ticks, 6); break;
            case XTR_LAUNCH_BOOST: sem::logic_flags16(cpu, 220); break;
            }
        }
        return true;
    }
    if (entry == broadcast_start_cue) {
        const auto cue = static_cast<u8>(cpu.d[0]);
        cpu.a[0] = xtr_broadcast_start_cue(memory, cue);
        cpu.d[7] |= 0xffffu;
        sem::logic_flags<8>(cpu, cue);
        return true;
    }

    const bool install = entry == install_start_palette;
    const bool restore = entry == restore_start_palette;
    const bool clear = restore || entry == clear_start_signal;
    if (!install && !clear && entry != show_start_signal) return false;
    if (install) {
        xtr_swap_signal_palette(memory, false);
        cpu.a[6] = 0xdff000;
    } else if (restore) {
        auto* redraw = memory.memory(memory.context, 0x8e1476, 2);
        redraw[0] = 0;
        redraw[1] = 1;
    }
    const auto signal = install ? u16{0} : static_cast<u16>(cpu.d[0]);
    XtrSignalStrips strips;
    if (!xtr_draw_signal_strips(memory, signal, clear, &strips)) return false;
    if (!clear) {
        cpu.a[0] = strips.art + 1024;
        cpu.a[3] = strips.art;
        cpu.d[0] = signal * 1024u;
    }
    cpu.a[1] = strips.first - strips.stride + 512u;
    cpu.a[2] = strips.second - strips.stride + 512u;
    cpu.a[4] = strips.first;
    cpu.a[5] = strips.second;
    cpu.d[1] = (cpu.d[1] & 0xffff0000u) | strips.offset;
    cpu.d[2] = strips.stride;
    cpu.d[6] |= 0xffffu;
    cpu.d[7] |= 0xffffu;
    cpu.x = 0;
    sem::logic_flags32(cpu, strips.last_pixels);
    if (restore) {
        const auto palette = xtr_swap_signal_palette(memory, true);
        cpu.a[0] = palette.first;
        cpu.a[1] = palette.second;
        cpu.a[2] = palette.display_first;
        cpu.a[3] = palette.display_second;
        cpu.a[5] = palette.saved;
        cpu.d[0] = (cpu.d[0] & 0xffff0000u) | palette.last_color;
        sem::logic_flags16(cpu, palette.last_color);
    }
    return true;
}
}
