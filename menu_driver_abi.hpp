#pragma once

#include "amiga_recomp/fragment_68020.hpp"
#include "amiga_recomp/semantics.hpp"
#include "menu_driver.h"

namespace xtr {
constexpr arecomp::u32 driver_setup_entry = 0x86fe40;
constexpr arecomp::u32 driver_leave_entry = 0x870186;
constexpr arecomp::u32 driver_modal_entry = 0x8701ca;
constexpr arecomp::u32 driver_poll_entry = 0x870260;
constexpr arecomp::u32 driver_computer_entry = 0x8706d2;
constexpr arecomp::u32 driver_start_grid_entry = 0x8738b8, driver_start_grid_return = 0x873928;

inline XtrPlayerCountAction select_player_count(arecomp::M68kState& cpu, XtrMenuMemory memory, arecomp::u16 count) {
    using namespace arecomp;
    const auto action = xtr_select_player_count(memory, count);
    if (action == XTR_PLAYERS_IGNORE_ADJUSTMENT) {
        const auto* p = memory.span(memory.context, 0x876a76, 2);
        sem::cmp16(cpu, (u16(p[0]) << 8) | p[1], 0);
        return action;
    }
    cpu.d[0] = count;
    cpu.a[0] = action == XTR_PLAYERS_OPEN_MODES ? 0x876c34 : u32(XTR_DRIVER_SETTINGS);
    const auto link = *memory.span(memory.context, XTR_DRIVER_LINK, 1);
    if (!link) sem::logic_flags<8>(cpu, 0);
    else if (action == XTR_PLAYERS_WAIT_FOR_HOST) sem::logic_flags16(cpu, 3);
    else sem::cmp<8>(cpu, *memory.span(memory.context, XTR_DRIVER_LINK_ROLE, 1), 1);
    return action;
}

inline bool start_driver_grid(arecomp::Runtime& rt, arecomp::M68kState& cpu, XtrMenuMemory memory) {
    using namespace arecomp;
    XtrStartingGrid grid;
    if (!xtr_seed_starting_grid(memory, &grid)) return false;
    const auto set_word = [&](unsigned reg, u16 value) {
        cpu.d[reg] = (cpu.d[reg] & 0xffff0000u) | value;
    };
    const auto humans = static_cast<u16>(grid.local + grid.linked);
    cpu.d[0] = sem::sub<16>(cpu, grid.mode, 1);
    // The linked-player pass leaves D1 at its last appended byte offset if
    // seat seven is linked, or at the linked type tag on its final mismatch.
    cpu.d[1] = grid.linked && humans == XTR_DRIVER_COUNT ? 2u * (XTR_DRIVER_COUNT - 1) : 2;
    set_word(2, grid.opponents);
    set_word(3, grid.requested_opponents ? humans : grid.mode);
    set_word(4, grid.requested_opponents ? XTR_DRIVER_COUNT - humans : grid.engine_class);
    cpu.d[5] = (cpu.d[5] & 0xffffff00u) | grid.engine_override;
    cpu.a[0] = XTR_DRIVER_SETTINGS;
    cpu.a[1] = grid.begin_mode;
    push_ram32_68020(rt, cpu, driver_start_grid_return);
    cpu.pc = cpu.a[1];
    return true;
}

inline bool set_up_driver_menu(arecomp::M68kState& cpu, XtrMenuMemory memory) {
    using namespace arecomp;
    XtrDriverSetup setup;
    if (!xtr_driver_setup(memory, &setup)) return false;
    // Live-out state after the baseline's SDL display bypass.
    cpu.d[0] = sem::add<32>(cpu, setup.last_marker, 8);
    cpu.d[1] = setup.count;
    cpu.d[7] = sem::sub<16>(cpu, setup.count, 1);
    cpu.a[0] = 0x877b14;
    cpu.a[1] = XTR_DRIVER_SELECTED + setup.first;
    cpu.a[2] = 0x877a7e;
    sem::logic_flags32(cpu, 0xd66c);
    return true;
}

inline void finish_computer_driver_list(arecomp::M68kState& cpu, arecomp::u32 end) {
    using namespace arecomp;
    cpu.a[0] = end;
    cpu.a[1] = XTR_DRIVER_TAKEN + XTR_DRIVER_COUNT;
    cpu.d[0] |= 0xffffu;
    cpu.d[1] = sem::add<32>(cpu, 7, 1);
}

inline bool poll_driver_menu(arecomp::Runtime& rt, arecomp::M68kState& cpu, XtrMenuMemory memory) {
    using namespace arecomp;
    XtrDriverPoll poll;
    if (!xtr_poll_drivers(memory, &poll)) return false;
    sem::logic_flags16(cpu, poll.cooldown);
    if (poll.cooldown) return true;
    cpu.d[6] = poll.controls;
    cpu.d[7] = (cpu.d[7] & 0xffff0000u) | poll.count;
    cpu.a[4] = XTR_DRIVER_CONFIRMED;
    cpu.a[5] = XTR_DRIVER_SELECTED;

    // Reconstruct the compatibility state seen by the remaining callers.
    // None of these display pointers are dereferenced by SDL.
    for (unsigned i = 0; i < (poll.count ? poll.count : 1u); ++i) {
        const auto& pick = poll.choices[i];
        cpu.d[0] = sem::add<16>(cpu, poll.first, i);
        sem::logic_flags<8>(cpu, pick.was_confirmed);
        switch (pick.action) {
        case XTR_DRIVER_IDLE: cpu.z = 1; break;
        case XTR_DRIVER_LOCKED: break;
        case XTR_DRIVER_LEFT:
        case XTR_DRIVER_RIGHT:
            cpu.a[0] = rt.read32(0x8766ca) + 0x1c0u * i;
            cpu.a[1] = cpu.a[0] + 0xe0;
            cpu.a[2] = 0x877b54;
            cpu.d[0] = 0x1a;
            cpu.d[1] = (cpu.d[1] & 0xffff0000u) | 4u;
            cpu.d[2] = rt.read32(cpu.a[2] + 4u * pick.driver);
            sem::logic_flags16(cpu, 10);
            break;
        case XTR_DRIVER_TAKEN_BY_ANOTHER:
        case XTR_DRIVER_ACCEPT:
            cpu.a[0] = 0x877b44 + 4u * i;
            cpu.a[1] = XTR_DRIVER_CONFIRMED;
            cpu.a[2] = XTR_DRIVER_SELECTED;
            cpu.a[3] = XTR_DRIVER_TAKEN;
            cpu.d[1] = (cpu.d[1] & 0xffff0000u) | pick.driver;
            if (pick.action == XTR_DRIVER_ACCEPT) {
                sem::add<16>(cpu, static_cast<u16>(pick.accepted_total - 1), 1);
                cpu.d[0] = poll.count;
                if (pick.done) cpu.a[0] = 0x8785f2;
                if (pick.filled_computer_slots) finish_computer_driver_list(cpu, pick.computer_end);
            }
            sem::logic_flags16(cpu, 10);
            break;
        }
        if (i + 1u < XTR_DRIVER_PADS) sem::cmp<16>(cpu, poll.count, i + 2u);
    }
    return true;
}

inline bool driver_menu_yield(arecomp::u32 pc) {
    return pc == 0x8701de || pc == 0x870218 || pc == 0x870232;
}

inline bool run_driver_menu(arecomp::Runtime& rt, arecomp::M68kState& cpu, XtrMenuMemory memory) {
    using namespace arecomp;
    const auto call = [&](u32 target, u32 resume) {
        push_ram32_68020(rt, cpu, resume);
        cpu.pc = target;
    };
    const auto leave = [&](u32 resume) {
        call(driver_leave_entry, resume);
    };
    const auto done = [&]() {
        const auto flag = rt.read8(XTR_DRIVER_DONE);
        sem::logic_flags<8>(cpu, flag);
        return flag != 0;
    };
    const auto failed = [&]() {
        sem::logic_flags16(cpu, cpu.d[0]);
        if (cpu.z) return false;
        rt.write8(XTR_DRIVER_LINK_FAILED, 0xff);
        return true;
    };

    switch (cpu.pc) {
    case driver_modal_entry:
        if (done()) {
            cpu.pc = driver_leave_entry;
            return true;
        }
        cpu.a[0] = 0x8785f2;
        sem::logic_flags<8>(cpu, rt.read8(XTR_DRIVER_LINK));
        if (cpu.z) cpu.pc = 0x8701de;
        else {
            sem::cmp<8>(cpu, rt.read8(XTR_DRIVER_LINK_ROLE), 1);
            if (cpu.z) call(0x86e0aa, 0x870202);
            else cpu.pc = 0x870232;
        }
        return true;
    case 0x8701de:
        if (!poll_driver_menu(rt, cpu, memory)) return false;
        if (done()) leave(0x8701f0);
        return true;
    case 0x870202:
        if (failed()) leave(0x870212);
        else cpu.pc = 0x870218;
        return true;
    case 0x870218:
        if (!poll_driver_menu(rt, cpu, memory)) return false;
        if (done()) call(0x86e082, 0x87022a);
        return true;
    case 0x870232:
        if (!poll_driver_menu(rt, cpu, memory)) return false;
        if (done()) call(0x86e082, 0x870244);
        return true;
    case 0x87022a: leave(0x870230); return true;
    case 0x870244: call(0x86e0aa, 0x87024a); return true;
    case 0x87024a:
        failed();
        finish_computer_driver_list(cpu, xtr_fill_computer_drivers(memory));
        leave(0x87025e);
        return true;
    case 0x8701f0: case 0x870212: case 0x870230: case 0x87025e:
        cpu.pc = pop_ram32_68020(rt, cpu);
        return true;
    default: return false;
    }
}
}
