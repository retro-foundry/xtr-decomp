#pragma once

#include "amiga_recomp/fragment_68020.hpp"
#include "amiga_recomp/semantics.hpp"
#include "menu_driver_abi.hpp"
#include "menu_race.h"

namespace xtr {
constexpr arecomp::u32 competition_open = 0x8737c2, competition_after_music = 0x8737e2;
constexpr arecomp::u32 competition_opened = 0x8737f8, competition_close = 0x873824;
constexpr arecomp::u32 competition_step = 0x873862, competition_step_return = 0x873890;
constexpr arecomp::u32 competition_grid_return = 0x873896, competition_begin_script = 0x873fd6;
constexpr arecomp::u32 competition_open_script = 0x873fb8, competition_select_course = 0x874030;
constexpr arecomp::u32 competition_drivers = 0x873ffe, competition_course_picker = 0x87405c;
constexpr arecomp::u32 competition_preview = 0x874090, competition_advance = 0x8740c2;

inline bool run_competition(arecomp::Runtime& rt, arecomp::M68kState& cpu, XtrMenuMemory memory) {
    using namespace arecomp;
    const auto leave = [&] { cpu.pc = pop_ram32_68020(rt, cpu); };
    const auto call = [&](u32 entry, u32 resume) {
        push_ram32_68020(rt, cpu, resume);
        cpu.pc = entry;
    };
    const auto opened = [&] {
        xtr_competition_opened(memory);
        sem::logic_flags32(cpu, 0xa918);
        leave();
    };

    switch (cpu.pc) {
    case competition_open: {
        const auto seen = xtr_competition_arm(memory);
        sem::logic_flags8(cpu, seen);
        if (seen) opened();
        else call(0x86d266, competition_after_music);
        return true;
    }
    case competition_after_music: {
        u16 mode;
        const u32 initializer = xtr_competition_initializer(memory, &mode);
        if (!initializer) return false;
        cpu.a[0] = XTR_DRIVER_SETTINGS;
        cpu.d[0] = (cpu.d[0] & 0xffff0000u) | sem::sub<16>(cpu, mode, 1);
        cpu.a[1] = initializer;
        call(initializer, competition_opened);
        return true;
    }
    case competition_opened:
        opened();
        return true;
    case competition_close:
        xtr_competition_close(memory, false);
        sem::logic_flags32(cpu, 0);
        leave();
        return true;
    case competition_step: case competition_grid_return: {
        const auto step = xtr_competition_next_action(memory, cpu.pc == competition_grid_return);
        switch (step.action) {
        case XTR_COMPETITION_UNWIND: case XTR_COMPETITION_CANCEL:
            xtr_competition_close(memory, step.action == XTR_COMPETITION_CANCEL);
            sem::logic_flags32(cpu, 0);
            leave();
            return true;
        case XTR_COMPETITION_BUILD_GRID: case XTR_COMPETITION_RUN_STEP:
            cpu.d[0] = (cpu.d[0] & 0xffff0000u) | step.step;
            sem::logic_flags16(cpu, step.step);
            if (step.action == XTR_COMPETITION_BUILD_GRID) {
                call(driver_start_grid_entry, competition_grid_return);
            } else {
                cpu.a[0] = 0x878500;
                cpu.d[0] = step.callback;
                sem::logic_flags32(cpu, step.callback);
                if (step.callback) {
                    cpu.a[0] = step.callback;
                    call(step.callback, competition_step_return);
                } else leave();
            }
            return true;
        case XTR_COMPETITION_INVALID_STEP: return false;
        }
        return false;
    }
    case competition_step_return:
        leave();
        return true;
    case competition_open_script: case competition_select_course: {
        const bool course = cpu.pc == competition_select_course;
        if (course) push_ram32_68020(rt, cpu, cpu.a[0]);
        cpu.a[0] = XTR_DRIVER_SETTINGS;
        sem::logic_flags8(cpu, rt.read8(XTR_DRIVER_LINK));
        // Keep the original serial-specific continuation outside the SDL
        // solo and local-split paths.
        if (course) cpu.pc = cpu.z ? competition_course_picker : 0x87403e;
        else cpu.pc = cpu.z ? competition_begin_script : 0x873fc6;
        return true;
    }
    case competition_begin_script: {
        u16 mode;
        cpu.a[1] = xtr_competition_begin_script(memory, &mode);
        if (!cpu.a[1]) return false;
        cpu.d[0] = (cpu.d[0] & 0xffff0000u) | sem::sub<16>(cpu, mode, 1);
        sem::logic_flags32(cpu, cpu.a[1]);
        leave();
        return true;
    }
    case competition_drivers: case competition_course_picker: case competition_preview: {
        const bool restore_saved_a0 = cpu.pc == competition_course_picker;
        const u16 screen = cpu.pc == competition_drivers ? 4 : restore_saved_a0 ? 5 : 6;
        cpu.a[1] = xtr_competition_screen(memory, screen);
        sem::logic_flags32(cpu, cpu.a[1]);
        if (restore_saved_a0) cpu.a[0] = pop_ram32_68020(rt, cpu);
        leave();
        return true;
    }
    case competition_advance:
        cpu.a[1] = xtr_competition_advance(memory);
        sem::logic_flags32(cpu, cpu.a[1]);
        leave();
        return true;
    default:
        return false;
    }
}

inline arecomp::u32 apply_competition_choice(arecomp::M68kState& cpu, XtrMenuMemory memory,
                                             XtrCompetitionOption option) {
    using namespace arecomp;
    const auto choice = xtr_choose_competition_option(memory, option);
    sem::cmp16(cpu, choice.adjustment, 0);
    if (choice.adjustment) return 0;
    if (option == XTR_PICK_SEASON) cpu.a[1] = 0x876c7c;
    if (option == XTR_PICK_CUP) cpu.a[1] = 0x876ccc;
    if (option == XTR_PICK_SINGLE_OPPONENTS)
        cpu.d[0] = (cpu.d[0] & 0xffff0000u) | choice.selected_opponents;
    cpu.a[0] = choice.next_menu ? choice.next_menu : u32(XTR_DRIVER_SETTINGS);
    if (option != XTR_PICK_BACK) {
        const auto last_word = option == XTR_PICK_CUP ? 7 : option == XTR_PICK_SINGLE_OPPONENTS
                             ? choice.selected_opponents : 3;
        sem::logic_flags16(cpu, last_word);
    }
    return choice.next_menu;
}

inline void adjust_single_opponents(arecomp::M68kState& cpu, XtrMenuMemory memory) {
    const auto choice = xtr_adjust_single_opponents(memory);
    cpu.a[0] = XTR_DRIVER_SETTINGS;
    cpu.d[0] = (cpu.d[0] & 0xffff0000u) | choice.count;
    cpu.d[1] = (cpu.d[1] & 0xffff0000u) | choice.capacity;
    cpu.x = choice.borrow;
    arecomp::sem::logic_flags16(cpu, choice.count);
}
}
