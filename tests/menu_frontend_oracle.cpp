#include "blocks.hpp"
#include "menu_flow.h"
#include "native_frame_oracle.hpp"
#include "program_image.hpp"
#include "frontend_startup.h"
#include "setup_options.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stack = 0x15000, stop = 0x17100, callback = 0x17200, init = 0x17300;
constexpr u32 menu = 0x18000, labels = 0x18100, items = 0x18200, options = 0x18400;
constexpr u32 active = 0x876890, state = 0x876894, leave = 0x8768c6, requested = 0x8768c7;
constexpr u32 primary = 0x878b32, secondary = 0x878b36, cooldown = 0x878b30, held = 0x876a7b;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrMenuMemory memory{&ram, [](void* context, u32 address, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(context);
        auto* start = ram.host_ptr(address);
        check(start && ram.host_ptr(address + size - 1) == start + size - 1, "Noncontiguous menu fixture");
        return start;
    }};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
    }

    M68kState initialize(u32 entry, unsigned sample) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x35062464u + 0x9115bu * i + sample * 23u;
            cpu.a[i] = 0x811223u + 0x516u * i + sample * 8u;
        }
        cpu.a[0] = menu;
        cpu.a[7] = stack;
        cpu.pc = entry;
        cpu.set_ccr(static_cast<u8>(sample & 31u));
        runtime.push32(cpu, stop);
        return cpu;
    }

    template<typename Boundary>
    void run(M68kState& cpu, Boundary end) {
        for (unsigned i = 0; i < 512; ++i) {
            if (end(cpu.pc)) return;
            // The SDL baseline bypasses the original beam wait and copper write.
            if (cpu.pc == 0x86e48c) cpu.pc = 0x86e49e;
            else if (cpu.pc == 0x86f394) cpu.pc = runtime.pop32(cpu); // The old color-register flash.
            else if (cpu.pc == 0x873804) cpu.pc = 0x873818;
            else if (cpu.pc == 0x873832) cpu.pc = 0x873846;
            else if (cpu.pc == 0x87400c) cpu.pc = 0x874020;
            else if (cpu.pc == 0x87406a) cpu.pc = 0x87407e;
            else if (cpu.pc == 0x87409e) cpu.pc = 0x8740b2;
            else runtime.step_block(cpu);
        }
        throw std::runtime_error("Original FrontEnd did not reach its expected boundary");
    }
};

void compare_cpu(const M68kState& expected, const M68kState& actual, unsigned sample) {
    if (expected.pc != actual.pc || expected.ccr() != actual.ccr()) {
        std::fprintf(stderr, "FrontEnd sample %u PC/CCR %06x/%02x, expected %06x/%02x\n",
                     sample, actual.pc, actual.ccr(), expected.pc, expected.ccr());
        throw std::runtime_error("Menu CPU boundary differs");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (expected.d[i] == actual.d[i] && expected.a[i] == actual.a[i]) continue;
        std::fprintf(stderr, "FrontEnd sample %u D/A%u %08x/%08x, expected %08x/%08x\n",
                     sample, i, actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
        throw std::runtime_error("Menu registers differ");
    }
}

void compare_ram(const Fixture& original, const Fixture& native, u32 address, unsigned size) {
    for (unsigned i = 0; i < size; ++i)
        check(original.ram.peek8(address + i) == native.ram.peek8(address + i), "Menu state byte differs");
}

void verify_competition_choices(Fixture& original, Fixture& native) {
    struct Choice { u32 entry, menu_return; XtrCompetitionOption option; };
    constexpr Choice entries[] = {
        {0x86ee4c, 0, XTR_PICK_SEASON}, {0x86eea4, 0x86eede, XTR_PICK_CUP},
        {0x86eef8, 0, XTR_PICK_THREE_WHEELER}, {0x86ef20, 0, XTR_PICK_FUEL_INJECTION},
        {0x86ef48, 0, XTR_PICK_TURBO_NUTTER}, {0x86ef88, 0x86efae, XTR_PICK_SINGLE_OPPONENTS},
        {0x86ee8c, 0x86eea2, XTR_PICK_BACK}, {0x86eee0, 0x86eef6, XTR_PICK_BACK},
        {0x86ef70, 0x86ef86, XTR_PICK_BACK}, {0x86eff0, 0x86f006, XTR_PICK_BACK},
    };
    unsigned count = 0;
    for (const auto [entry, menu_return, option] : entries)
        for (u16 adjustment : {0, 1, 0xffff, 0x8000})
            for (u16 selected : {0, 1, 6}) {
                for (auto* f : {&original, &native}) {
                    f->ram.write16(0x876a76, adjustment);
                    f->ram.write16(0x876a7c, selected);
                    f->ram.write8(0x876a7a, 0x44);
                    f->ram.write16(0x876894, 0x1234);
                    f->ram.write16(0x876c92, selected);
                    f->ram.write16(0x876ce2, selected + 2);
                    for (u32 offset : {2, 0xe, 0x62, 0x64})
                        f->ram.write16(XTR_DRIVER_SETTINGS + offset, 0xabcd);
                }
                auto a = original.initialize(entry, count);
                auto b = native.initialize(entry, count);
                original.run(a, [](u32 pc) { return pc == stop || pc == XTR_MENU_OPEN_ENTRY; });
                if (run_native_frame(b, [&](auto* f) { return xtr_competition_choice_frame(f, native.memory, option); })) {
                    check(menu_return != 0, "Unexpected competition submenu");
                    native.runtime.push32(b, menu_return);
                    b.pc = XTR_MENU_OPEN_ENTRY;
                } else b.pc = native.runtime.pop32(b);
                compare_cpu(a, b, count++);
                if (a.pc == XTR_MENU_OPEN_ENTRY)
                    compare_ram(original, native, a.a[7], 4);
                compare_ram(original, native, 0x876a76, 8);
                compare_ram(original, native, 0x876894, 2);
                compare_ram(original, native, XTR_DRIVER_SETTINGS, 0x66);
            }
    std::printf("%u competition choices matched\n", count);
}

void verify_opponents(Fixture& original, Fixture& native) {
    constexpr u32 entry = 0x86efb0;
    unsigned count = 0;
    for (u16 local : {0, 1, 2, 4, 8})
        for (u16 linked : {0, 1, 3})
            for (u16 before : {0, 1, 4, 7, 0xffff})
                for (u16 change : {0xffff, 0, 1}) {
                    for (auto* f : {&original, &native}) {
                        f->ram.write16(XTR_DRIVER_SETTINGS + 0xa, local);
                        f->ram.write16(XTR_DRIVER_SETTINGS + 0xc, linked);
                        f->ram.write16(0x876a7c, before);
                        f->ram.write16(0x876a76, change);
                    }
                    auto a = original.initialize(entry, count);
                    auto b = native.initialize(entry, count);
                    original.run(a, [](u32 pc) { return pc == stop; });
                    run_native_frame(b, [&](auto* f) { xtr_single_opponents_frame(f, native.memory); return true; });
                    b.pc = native.runtime.pop32(b);
                    compare_cpu(a, b, count++);
                    compare_ram(original, native, 0x876a7c, 2);
                }
    std::printf("%u Single Race opponent adjustments matched\n", count);
}

void verify_menu_keys(Fixture& original, Fixture& native) {
    constexpr u32 raw = 0x8768d0, prefs = 0x878658;
    constexpr u32 sequences[] = {0x86f3f2, 0x86f401, 0x86f417, 0x86f41e};
    unsigned edges = 0;
    for (const auto sequence : sequences) {
        auto reset = original.initialize(0x86f2ea, edges);
        original.run(reset, [](u32 pc) { return pc == stop; });
        xtr_reset_menu_key_sequences(native.memory);
        for (auto* f : {&original, &native})
            for (u32 i = 0; i < 4; ++i) f->ram.write8(prefs + i, 0);
        const auto length = original.ram.peek8(sequence + 1);
        auto input = [&](u8 key) {
            original.ram.write8(raw, key);
            native.ram.write8(raw, key);
            auto cpu = original.initialize(0x86f30c, edges++);
            cpu.d[1] = 0; // The decoder indexes by D1.w after writing its low byte.
            original.run(cpu, [](u32 pc) { return pc == stop; });
            xtr_process_menu_raw_key(native.memory, key);
            compare_ram(original, native, raw, 1);
            compare_ram(original, native, prefs, 4);
            for (u32 p : sequences) compare_ram(original, native, p, 1);
        };
        input(original.ram.peek8(sequence + 2));
        input(0xff); // An idle field keeps the partial match.
        input(0); // The next wrong key clears the cursor.
        for (unsigned repeat = 0; repeat < 2; ++repeat) {
            for (unsigned i = 0; i < length; ++i) input(original.ram.peek8(sequence + 2 + i));
            unsigned flags = 0;
            for (u32 i = 0; i < 4; ++i) flags += native.ram.peek8(prefs + i) != 0;
            check(flags == 1u - repeat, "The completed key sequence did not toggle exactly one option");
        }
    }
    std::printf("%u menu key edges matched all four original sequences\n", edges);
}

void verify_competition_flow(Fixture& original, Fixture& native) {
    unsigned count = 0;
    const auto seed = [&](u16 mode, u16 step, u8 opened, u8 finished, u8 release, u8 cancel, u8 repeat) {
        for (auto* f : {&original, &native}) {
            f->ram.write16(XTR_DRIVER_SETTINGS, mode);
            f->ram.write16(0x878548, step);
            f->ram.write32(0x878544, options);
            f->ram.write16(options, 2);
            f->ram.write8(0x878566, finished);
            f->ram.write8(0x878568, opened);
            f->ram.write8(0x878569, release);
            f->ram.write8(0x87856a, cancel);
            f->ram.write8(0x87856b, repeat);
            f->ram.write32(0x876418, 0xffeeddcc);
            f->ram.write32(0x87645a, 0xccaabbdd);
            f->ram.write16(0x876894, 3);
            f->ram.write8(0x8768c7, 0);
        }
    };
    const auto verify = [&](const M68kState& a, const M68kState& b) {
        compare_cpu(a, b, count++);
        compare_ram(original, native, 0x878544, 6);
        compare_ram(original, native, 0x878566, 6);
        compare_ram(original, native, 0x876418, 4);
        compare_ram(original, native, 0x87645a, 4);
        compare_ram(original, native, 0x876894, 2);
        compare_ram(original, native, 0x8768c7, 1);
        if (a.a[7] < stack) compare_ram(original, native, a.a[7], stack - a.a[7]);
    };
    for (u16 mode = 1; mode <= 4; ++mode)
        for (u8 opened : {0, 0xff}) {
            seed(mode, 0xcdef, opened, 0xfb, 0x64, 0x35, 0x20);
            auto a = original.initialize(XTR_COMPETITION_OPEN, count);
            auto b = native.initialize(XTR_COMPETITION_OPEN, count);
            original.run(a, [](u32 pc) { return pc == stop || pc == 0x86d266; });
            check(run_native_frame(b, [&](auto* f) { return xtr_menu_competition_frame(f, native.memory); }), "C competition open failed");
            verify(a, b);
            if (!opened) {
                a.pc = original.runtime.pop32(a);
                b.pc = native.runtime.pop32(b);
                const u32 init = original.ram.peek32(0x87392a + 4u * (mode - 1));
                original.run(a, [init](u32 pc) { return pc == init; });
                check(run_native_frame(b, [&](auto* f) { return xtr_menu_competition_frame(f, native.memory); }), "C competition initializer failed");
                verify(a, b);

                a.pc = original.runtime.pop32(a);
                b.pc = native.runtime.pop32(b);
                original.run(a, [](u32 pc) { return pc == stop; });
                check(run_native_frame(b, [&](auto* f) { return xtr_menu_competition_frame(f, native.memory); }), "C competition open did not return");
                verify(a, b);
            }
        }
    for (u32 entry : {XTR_COMPETITION_STEP, XTR_COMPETITION_GRID_RETURN, XTR_COMPETITION_CLOSE})
        for (u16 step : {0, 1, 2, 3, 0xffff})
            for (unsigned flags = 0; flags < 16; ++flags) {
                seed(1, step, 0x88, flags & 1 ? 0x80 : 0, flags & 2 ? 0x80 : 0,
                     flags & 4 ? 0x80 : 0, flags & 8 ? 0x80 : 0);
                auto a = original.initialize(entry, count);
                auto b = native.initialize(entry, count);
                const u32 callback = step < 4 ? original.ram.peek32(0x878500 + 4u * step) : XTR_DRIVER_START_GRID_ENTRY;
                original.run(a, [callback](u32 pc) { return pc == stop || pc == callback; });
                check(run_native_frame(b, [&](auto* f) { return xtr_menu_competition_frame(f, native.memory); }), "C competition phase failed");
                verify(a, b);
            }
    for (u32 entry : {XTR_COMPETITION_BEGIN_SCRIPT, XTR_COMPETITION_DRIVERS, XTR_COMPETITION_COURSE_PICKER,
                       XTR_COMPETITION_PREVIEW, XTR_COMPETITION_ADVANCE, XTR_COMPETITION_STEP_RETURN})
        for (u16 mode = 1; mode <= 4; ++mode) {
            seed(mode, 0xffff, 0x80, 0, 0, 0, 0);
            auto a = original.initialize(entry, count);
            auto b = native.initialize(entry, count);
            if (entry == XTR_COMPETITION_BEGIN_SCRIPT) a.a[0] = b.a[0] = XTR_DRIVER_SETTINGS;
            if (entry == XTR_COMPETITION_COURSE_PICKER) {
                original.runtime.push32(a, 0x818000);
                native.runtime.push32(b, 0x818000);
            }
            original.run(a, [](u32 pc) { return pc == stop; });
            check(run_native_frame(b, [&](auto* f) { return xtr_menu_competition_frame(f, native.memory); }), "C competition script failed");
            verify(a, b);
        }
    std::printf("%u competition phases and continuations matched\n", count);
}

void verify_dispatch(Fixture& original, Fixture& native) {
    unsigned sample = 0;
    for (const bool run_callback : {false, true})
        for (const bool transition : {false, true})
            for (const bool stop_menu : {false, true})
                for (unsigned screen = 0; screen < 7; ++screen) {
                    for (auto* f : {&original, &native}) {
                        f->ram.write32(active, run_callback ? callback : 0);
                        f->ram.write16(state, static_cast<u16>(screen));
                        f->ram.write8(requested, transition ? 0xff : 0);
                        f->ram.write8(leave, stop_menu ? 0xff : 0);
                        for (unsigned i = 0; i < 6; ++i) {
                            f->ram.write32(0x876896 + 8 * i, callback + 2 * i);
                            f->ram.write32(0x87689a + 8 * i, init + 2 * i);
                        }
                    }
                    auto expected = original.initialize(XTR_MENU_DISPATCH_ENTRY, sample);
                    auto actual = native.initialize(XTR_MENU_DISPATCH_ENTRY, sample);
                    original.runtime.step_block(expected); // Do not match the initial dispatch PC.
                    const auto boundary = [](u32 pc) {
                        return pc == stop || pc == XTR_MENU_DISPATCH_ENTRY || pc == callback || (pc >= init && pc < init + 12);
                    };
                    original.run(expected, boundary);
                    run_native_frame(actual, [&](auto* f) { xtr_dispatch_menu(f, native.memory); return true; });
                    compare_cpu(expected, actual, sample);
                    while (expected.pc != XTR_MENU_DISPATCH_ENTRY && expected.pc != stop) {
                        compare_ram(original, native, expected.a[7], 4);
                        expected.pc = original.runtime.pop32(expected);
                        actual.pc = native.runtime.pop32(actual);
                        original.run(expected, boundary);
                        run_native_frame(actual, [&](auto* f) { xtr_dispatch_menu(f, native.memory); return true; });
                        compare_cpu(expected, actual, sample);
                    }
                    compare_ram(original, native, active, 6);
                    compare_ram(original, native, leave, 2);
                    ++sample;
                }
    std::printf("%u FrontEnd dispatcher passes matched\n", sample);
}

void verify_fire(Fixture& original, Fixture& native) {
    constexpr std::array<u32, 3> entries{XTR_TITLE_FIRE_ENTRY, XTR_RESULTS_FIRE_ENTRY, XTR_AWARD_FIRE_ENTRY};
    constexpr std::array<u32, 3> latches{held, 0x877a52, 0x8784e1};
    constexpr std::array<u32, 3> confirms{0x8773f2, 0x877a51, 0x8784e0};
    unsigned sample = 0;
    for (unsigned context = 0; context < entries.size(); ++context)
        for (const u16 wait : {0, 3, 0xfffe})
            for (const u8 latch : {0, 1, 0x80, 0xff})
                for (const u32 p : {0u, 16u, 0x80000000u, 0x80000011u})
                    for (const u32 s : {0u, 16u, 0x80000000u, 0x80000011u}) {
                        for (auto* f : {&original, &native}) {
                            f->ram.write16(cooldown, wait);
                            f->ram.write32(primary, p);
                            f->ram.write32(secondary, s);
                            f->ram.write8(latches[context], latch);
                            f->ram.write8(confirms[context], static_cast<u8>(sample % 2 ? 7 : 0));
                        }
                        auto expected = original.initialize(entries[context], sample);
                        auto actual = native.initialize(entries[context], sample);
                        original.run(expected, [](u32 pc) { return pc == stop; });
                        run_native_frame(actual, [&](auto* f) { xtr_menu_fire_frame(f, native.memory, static_cast<XtrMenuFireContext>(context)); return true; });
                        actual.pc = native.runtime.pop32(actual);
                        compare_cpu(expected, actual, sample);
                        compare_ram(original, native, latches[context], 1);
                        compare_ram(original, native, confirms[context], 1);
                        ++sample;
                    }
    std::printf("%u title, results and award confirm polls matched\n", sample);
}

void verify_navigation(Fixture& original, Fixture& native) {
    unsigned polls = 0, moves = 0;
    constexpr std::array<u32, 6> targets{stop, 0x86e4da, 0x86e52a, 0x86e586, 0x86e57c, 0x86e590};
    constexpr std::array<u32, 6> returns{stop, 0x86e344, 0x86e35a, 0x86e370, 0x86e386, 0x86e3aa};
    for (const u16 wait : {0, 1, 0xfffe})
        for (const u8 latch : {0, 1, 0x80, 0xff})
            for (unsigned keys = 0; keys < 64; ++keys) {
                for (auto* f : {&original, &native}) {
                    f->ram.write32(primary, (keys & 31) | (keys >= 32 ? 0x80000000 : 0));
                    f->ram.write8(held, latch);
                    f->ram.write16(cooldown, wait);
                }
                auto expected = original.initialize(XTR_MENU_INPUT_ENTRY, polls);
                auto actual = native.initialize(XTR_MENU_INPUT_ENTRY, polls);
                original.run(expected, [&](u32 pc) {
                    for (const auto addr : targets)
                        if (pc == addr) return true;
                    return false;
                });
                const auto action = run_native_frame(actual, [&](auto* f) { return xtr_menu_input_frame(f, native.memory); });
                actual.pc = targets[action];
                if (action == XTR_MENU_IDLE) native.runtime.pop32(actual);
                else native.runtime.push32(actual, returns[action]);
                compare_cpu(expected, actual, polls);
                if (action != XTR_MENU_IDLE) compare_ram(original, native, actual.a[7], 4);
                compare_ram(original, native, held, 1);
                ++polls;
            }
    for (const u32 entry : {XTR_MENU_OPEN_ENTRY, XTR_MENU_UP_ENTRY, XTR_MENU_DOWN_ENTRY})
        for (unsigned count = 1; count <= 8; ++count)
            for (unsigned selected = 0; selected < count; ++selected)
                for (unsigned pattern = 0; pattern < 8; ++pattern) {
                    const bool open = entry == XTR_MENU_OPEN_ENTRY;
                    const bool down = entry == XTR_MENU_DOWN_ENTRY;
                    for (auto* f : {&original, &native}) {
                        f->ram.write32(0x876a72, menu);
                        f->ram.write32(menu, labels);
                        f->ram.write32(menu + 0x10, 0x11188);
                        f->ram.write16(menu + 0x18, static_cast<u16>(count));
                        f->ram.write16(menu + 0x16, static_cast<u16>(selected));
                        for (unsigned i = 0; i < count; ++i) {
                            f->ram.write32(labels + i * 4, items + i * 8);
                            const bool disabled = (i * 7 + pattern) % 5 < 2 && (i != selected || open);
                            f->ram.write8(items + i * 8, disabled ? 1 : i == selected ? 2 : 0);
                        }
                    }
                    auto expected = original.initialize(entry, moves);
                    auto actual = native.initialize(entry, moves);
                    const u32 exit = open ? 0x86e4ce : down ? 0x86e576 : 0x86e524;
                    original.run(expected, [&](u32 pc) { return pc == exit; });
                    check(run_native_frame(actual, [&](auto* f) { return xtr_menu_cursor_frame(f, native.memory, open, down); }), "Native cursor rejected authored-style menu");
                    actual.pc = exit;
                    compare_cpu(expected, actual, moves++);
                    compare_ram(original, native, menu, 0x1a);
                    compare_ram(original, native, items, count * 8);
                    compare_ram(original, native, 0x876418, 4);
                }
    std::printf("%u priority and debounce polls and %u option cursor updates matched\n", polls, moves);
}

void verify_setup(Fixture& original, Fixture& native) {
    constexpr u32 prefs = XTR_BOOT_PREFERENCES;
    constexpr std::array<u32, XTR_SETUP_OPTIONS> actions{
        0x86eaca, 0x86eaf6, 0x86eb04, 0x86eb3a, 0x86eb7c, 0x86eb8a, 0x86eb98, 0x86eba6, 0x86ebb4,
    };
    constexpr std::array<u32, XTR_SETUP_OPTIONS> captions{
        0x86ebf6, 0x86ec14, 0x86ec36, 0x86ec86, 0x86ece0, 0x86ed00, 0x86ed22, 0x86ed44, 0x86ed66,
    };
    unsigned sample = 0;
    for (unsigned option = 0; option < XTR_SETUP_OPTIONS; ++option)
        for (const u16 start : {0xffff, 0, 1, 2, 5, 8, 9, 0x7fff})
            for (const u16 adjustment : {0xffff, 0, 1}) {
                for (auto* f : {&original, &native}) {
                    f->ram.write16(0x876a76, adjustment);
                    f->ram.write16(prefs + 4, start);
                    f->ram.write16(prefs + 0x12, start);
                    f->ram.write16(0x876a7e, start);
                    f->ram.write16(0x87c8b0, 9);
                    f->ram.write16(0x87c8b2, 7);
                    for (const auto byte : {8, 9, 0x10, 0x6a, 0x6b, 0x6c})
                        f->ram.write8(prefs + byte, static_cast<u8>(start));
                }
                auto expected = original.initialize(actions[option], sample);
                auto actual = native.initialize(actions[option], sample);
                original.run(expected, [](u32 pc) { return pc == stop; });
                check(run_native_frame(actual, [&](auto* f) { return xtr_setup_frame(f, native.memory, false); }), "Missing C Setup action");
                actual.pc = native.runtime.pop32(actual);
                compare_cpu(expected, actual, sample++);
                compare_ram(original, native, prefs, 0x6d);
                compare_ram(original, native, 0x876a7e, 2);
            }
    const unsigned updates = sample;
    for (unsigned option = 0; option < XTR_SETUP_OPTIONS; ++option)
        for (unsigned choice = 0; choice < 6; ++choice) {
            for (auto* f : {&original, &native}) {
                f->ram.write16(prefs + 4, 3 + choice);
                f->ram.write16(prefs + 0x12, choice ? choice - 1 : 0xffff);
                f->ram.write16(0x876a7e, choice);
                for (const auto byte : {8, 9, 0x10, 0x6a, 0x6b, 0x6c})
                    f->ram.write8(prefs + byte, static_cast<u8>(choice));
                for (const u32 name : {0x88400cu + 32 * choice, 0x883df0u + 34 * (choice ? choice - 1 : 0)})
                    for (unsigned i = 0; i < 12; ++i)
                        f->ram.write8(name + i, i == choice && choice % 2 ? 0 : static_cast<u8>('A' + i));
            }
            auto expected = original.initialize(captions[option], sample);
            auto actual = native.initialize(captions[option], sample);
            if (choice == 1) actual.d[0] = expected.d[0] = 0;
            if (choice == 2) actual.d[0] = expected.d[0] = 0xf52111a5;
            original.run(expected, [](u32 pc) { return pc == stop; });
            check(run_native_frame(actual, [&](auto* f) { return xtr_setup_frame(f, native.memory, false); }), "Missing C Setup caption");
            actual.pc = native.runtime.pop32(actual);
            compare_cpu(expected, actual, sample++);
            for (const u32 text : {0x876f63u, 0x876f81u, 0x876f98u})
                compare_ram(original, native, text, text == 0x876f63 ? 2 : 14);
        }
    std::printf("%u Setup action and %u caption cases matched\n", updates, sample - updates);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored FrontEnd.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify_dispatch(original, native);
        verify_fire(original, native);
        verify_navigation(original, native);
        verify_setup(original, native);
        verify_competition_choices(original, native);
        verify_opponents(original, native);
        verify_menu_keys(original, native);
        verify_competition_flow(original, native);
        return 0;
    } catch (const FatalError& error) {
        std::fprintf(stderr, "%s at %06x\n", error.reason, error.address);
    } catch (const GuestFault& error) {
        std::fprintf(stderr, "Guest fault %u at %06x\n", unsigned(error.vector), error.address);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
