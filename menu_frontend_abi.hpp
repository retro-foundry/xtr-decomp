#pragma once

#include "amiga_recomp/fragment_68020.hpp"
#include "amiga_recomp/semantics.hpp"
#include "menu_frontend.h"

namespace xtr {
constexpr arecomp::u32 menu_dispatch_entry = 0x86d926;
constexpr arecomp::u32 menu_after_callback = 0x86d932;
constexpr arecomp::u32 menu_finish_pass = 0x86d95e;
constexpr arecomp::u32 menu_input_entry = 0x86e31e;
constexpr arecomp::u32 menu_open_entry = 0x86e486;
constexpr arecomp::u32 menu_up_entry = 0x86e4da;
constexpr arecomp::u32 menu_down_entry = 0x86e52a;
constexpr arecomp::u32 menu_draw_entry = 0x86e3b4;
constexpr arecomp::u32 title_fire_entry = 0x86f686;
constexpr arecomp::u32 results_fire_entry = 0x86f788;
constexpr arecomp::u32 award_fire_entry = 0x8736ee;

inline void dispatch_menu(arecomp::Runtime& rt, arecomp::M68kState& cpu, XtrMenuMemory memory) {
    using namespace arecomp;
    if (cpu.pc == menu_dispatch_entry) {
        const auto callback = xtr_menu_callback(memory);
        cpu.d[0] = callback;
        sem::logic_flags32(cpu, callback);
        if (callback) {
            cpu.a[0] = callback;
            push_ram32_68020(rt, cpu, menu_after_callback);
            cpu.pc = callback;
            return;
        }
        cpu.pc = menu_after_callback;
    }
    if (cpu.pc == menu_after_callback) {
        const auto change = xtr_menu_transition(memory);
        sem::logic_flags<8>(cpu, change.requested);
        if (change.requested) {
            cpu.d[0] = (cpu.d[0] & 0xffff0000u) | change.state;
            sem::logic_flags16(cpu, change.state);
            if (change.state) {
                cpu.d[0] = (cpu.d[0] & 0xffff0000u) | sem::sub<16>(cpu, change.state, 1);
                sem::logic_flags32(cpu, change.callback);
                cpu.a[0] = change.initializer;
                push_ram32_68020(rt, cpu, menu_finish_pass);
                cpu.pc = change.initializer;
                return;
            }
        }
    }
    const auto stop = xtr_menu_exit_requested(memory);
    sem::logic_flags<8>(cpu, stop);
    cpu.pc = stop ? pop_ram32_68020(rt, cpu) : menu_dispatch_entry;
}

inline XtrMenuInput poll_menu(arecomp::M68kState& cpu, XtrMenuMemory memory) {
    const auto poll = xtr_poll_menu(memory);
    if (poll.cooldown) {
        arecomp::sem::logic_flags16(cpu, poll.cooldown);
    } else {
        cpu.d[0] = poll.controls;
        arecomp::sem::logic_flags32(cpu, poll.controls);
        if (poll.action == XTR_MENU_FIRE || (poll.action == XTR_MENU_IDLE && (poll.controls & 16)))
            arecomp::sem::logic_flags<8>(cpu, poll.held);
        else cpu.z = poll.action == XTR_MENU_IDLE;
    }
    return poll.action;
}

inline void poll_menu_fire(arecomp::M68kState& cpu, XtrMenuMemory memory, XtrMenuFireContext context) {
    const auto poll = xtr_poll_menu_fire(memory, context);
    if (poll.cooldown) {
        arecomp::sem::logic_flags16(cpu, poll.cooldown);
    } else {
        cpu.d[0] = poll.controls;
        arecomp::sem::logic_flags32(cpu, poll.controls);
        if (poll.checked_latch) arecomp::sem::logic_flags<8>(cpu, poll.held);
        else cpu.z = 1;
    }
}

inline bool place_menu_cursor(arecomp::M68kState& cpu, XtrMenuMemory memory, bool open, bool down) {
    XtrMenuCursor cursor;
    const bool ok = open ? xtr_open_menu(memory, cpu.a[0], &cursor) : xtr_move_menu_cursor(memory, down, &cursor);
    if (!ok) return false;
    cpu.a[0] = cursor.menu;
    cpu.a[1] = cursor.item;
    cpu.d[0] = (cpu.d[0] & 0xffff0000u) | cursor.selected;
    if (down) cpu.d[1] = (cpu.d[1] & 0xffff0000u) | cursor.last;
    if (cursor.changed_extend) cpu.x = cursor.extend;
    arecomp::sem::logic_flags16(cpu, open ? 2 : cursor.selected);
    return true;
}
}
