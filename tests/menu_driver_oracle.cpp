#include "blocks.hpp"
#include "control_editor.h"
#include "menu_flow.h"
#include "native_frame_oracle.hpp"
#include "menu_race.h"
#include "program_image.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stop = 0x17100;
constexpr u32 settings = 0x8785f2, controls = 0x878b36, wait = 0x878b30;
constexpr u32 send_drivers = 0x86e082, receive_drivers = 0x86e0aa;
constexpr u32 free_screen = 0x8701bc;
constexpr u32 original_driver_setup = 0x86fe40, art_aliases = 0x877a5e;

void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    std::array<u16, XTR_CONTROL_SLOTS> sampled_pads{};
    const XtrMenuMemory memory{&ram, [](void* context, u32 addr, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(context);
        auto* p = ram.host_ptr(addr);
        check(p && ram.host_ptr(addr + size - 1) == p + size - 1, "Invalid driver fixture RAM");
        return p;
    }};

    Fixture(const xtr::ProgramImage& image, bool bytecode) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (bytecode) generated::install_blocks(runtime.blocks());
    }

    void seed(unsigned sample, unsigned first, unsigned count, unsigned role, bool linked) {
        for (unsigned i = 0; i < 0x164; ++i)
            ram.write8(XTR_DRIVER_DONE + i, static_cast<u8>(sample + i * 159u));
        ram.write8(XTR_DRIVER_DONE, 0);
        ram.write16(XTR_DRIVER_FIRST, static_cast<u16>(first));
        ram.write16(XTR_DRIVER_LOCAL_COUNT, static_cast<u16>(count));
        ram.write16(XTR_DRIVER_CONFIRMED_COUNT, 0);
        ram.write8(XTR_DRIVER_LINK_ROLE, static_cast<u8>(role));
        ram.write8(XTR_DRIVER_LINK, linked ? 0xff : 0);
        ram.write8(XTR_DRIVER_LINK_FAILED, 0);
        ram.write16(settings + 10, static_cast<u16>(count + first));
        ram.write16(settings + 12, 0);
        ram.write32(0x8766ca, 0x2e000 + 2 * sample);
        ram.write32(0x8766e8, 0x30000 + 2 * sample);
        ram.write32(0x876702, 0x42000 + 2 * sample);
        ram.write32(0x876756, 0x56000 + 2 * sample);
        ram.write16(wait, 0);
        ram.write32(controls, 0);
        for (unsigned i = 0; i < XTR_DRIVER_COUNT; ++i) {
            ram.write16(XTR_DRIVER_SELECTED + 2 * i, static_cast<u16>((i + sample) & 7));
            ram.write8(XTR_DRIVER_TAKEN + i, 0);
            ram.write8(XTR_DRIVER_CONFIRMED + i, 0);
        }
    }

    M68kState start(u32 entry, unsigned sample) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0xb7ae2480u + i * 0x1372u + 17u * sample;
            cpu.a[i] = 0x821422u + i * 162u + 2u * sample;
        }
        cpu.pc = entry;
        cpu.a[7] = 0x15000;
        cpu.set_ccr(static_cast<u8>(sample & 31));
        runtime.push32(cpu, stop);
        return cpu;
    }

    template<class End>
    void run_original(M68kState& cpu, End end) {
        for (unsigned i = 0; i < 8192; ++i) {
            switch (cpu.pc) {
            // The SDL baseline already replaces only these hardware operations.
            case 0x86fbd6: case 0x87b148: cpu.pc = runtime.pop32(cpu); break;
            case 0x86fefa: cpu.pc = 0x870160; break;
            case 0x870166: cpu.pc = 0x87017a; break;
            case 0x870194: cpu.pc = 0x8701a8; break;
            case 0x870444: cpu.pc = 0x8705c4; break;
            case 0x87062e: cpu.pc = 0x8706a4; break;
            // These calls read physical ports. Exercise the remaining scan,
            // key lookup and action priority on the decoded SDL inputs.
            case 0x87242c: case 0x87254e: case 0x872670: case 0x8726be: {
                const unsigned port = cpu.pc == 0x87242c ? 0 : cpu.pc == 0x87254e ? 1 :
                                      cpu.pc == 0x872670 ? 2 : 3;
                cpu.d[6] = sampled_pads[port];
                cpu.pc = runtime.pop32(cpu);
                break;
            }
            default: runtime.step_block(cpu); break;
            }
            if (end(cpu.pc)) return;
        }
        throw std::runtime_error("Original driver menu missed its boundary");
    }
};

void compare_memory(const Fixture& original, const Fixture& native, u32 addr, unsigned size, unsigned sample) {
    for (unsigned i = 0; i < size; ++i) {
        if (original.ram.peek8(addr + i) == native.ram.peek8(addr + i)) continue;
        std::fprintf(stderr, "Driver case %u RAM differs at %06x\n", sample, addr + i);
        throw std::runtime_error("Driver tables differ");
    }
}

void compare(const Fixture& original, const Fixture& native, const M68kState& a, const M68kState& b,
             unsigned sample) {
    if (a.pc != b.pc || a.ccr() != b.ccr()) {
        std::fprintf(stderr, "Driver case %u PC/CCR %06x/%02x expected %06x/%02x\n",
                     sample, b.pc, b.ccr(), a.pc, a.ccr());
        throw std::runtime_error("Driver CPU boundary differs");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (a.d[i] == b.d[i] && a.a[i] == b.a[i]) continue;
        std::fprintf(stderr, "Driver case %u D/A%u %08x/%08x expected %08x/%08x\n",
                     sample, i, b.d[i], b.a[i], a.d[i], a.a[i]);
        throw std::runtime_error("Driver registers differ");
    }
    const auto same = [&](u32 addr, unsigned size) {
        compare_memory(original, native, addr, size, sample);
    };
    same(XTR_DRIVER_DONE, 0x164);
    same(XTR_DRIVER_DISPLAY, 4);
    same(XTR_DRIVER_LINK_FAILED, 1);
    same(0x87645a, 4);
    same(0x876894, 2);
    same(0x8768c7, 1);
    same(wait, 2);
    if (a.a[7] < 0x15000) same(a.a[7], 0x15000 - a.a[7]);
}

void verify_setup(Fixture& original, Fixture& native) {
    unsigned sample = 0;
    for (unsigned role : {0u, 1u, 2u})
        for (unsigned count = 1; count <= 4; ++count)
            for (unsigned first = 0; first <= 4; ++first) {
                for (auto* f : {&original, &native}) {
                    f->seed(sample, first, count, role, role != 0);
                    f->ram.write16(settings + 10, static_cast<u16>(role ? first : count));
                    f->ram.write16(settings + 12, static_cast<u16>(role ? count : 0));
                }
                auto a = original.start(original_driver_setup, sample);
                original.run_original(a, [](u32 pc) { return pc == stop; });
                check(xtr_driver_setup(native.memory), "Driver setup rejected a valid fixture");
                // There is no guest sprite/blitter now. The artwork pointer table
                // is untouched, while the driver-selection state still matches.
                for (u32 pc = art_aliases; pc < XTR_DRIVER_FIRST; ++pc)
                    check(native.ram.peek8(pc) == static_cast<u8>(sample + (pc - XTR_DRIVER_DONE) * 159u),
                          "C setup still writes retired artwork aliases");
                compare_memory(original, native, XTR_DRIVER_DONE, art_aliases - XTR_DRIVER_DONE, sample);
                compare_memory(original, native, XTR_DRIVER_FIRST,
                               XTR_DRIVER_DONE + 0x164 - XTR_DRIVER_FIRST, sample);
                compare_memory(original, native, XTR_DRIVER_DISPLAY, 4, sample++);
            }
    std::printf("%u roster initializations matched\n", sample);
}

void verify_polls(Fixture& original, Fixture& native) {
    constexpr std::array<u32, 13> pads{
        0, 0x80030201, 4, 8, 12, 16, 28, 0x04040404, 0x08080808, 0x10101010,
        0x08100410, 0x100c100c, 0x1c1c1c1c,
    };
    unsigned sample = 0;
    for (unsigned mode : {0u, 1u, 2u})
        for (unsigned count = 0; count <= 4; ++count)
            for (unsigned first : {0u, 1u, 2u, 4u})
                for (unsigned scenario = 0; scenario < 6; ++scenario)
                    for (u32 input : pads) {
                        for (auto* f : {&original, &native}) {
                            f->seed(sample, first, count, mode, mode != 0);
                            f->ram.write16(settings + 10, static_cast<u16>(count));
                            f->ram.write32(controls, input);
                            if (scenario == 1) f->ram.write16(wait, 10);
                            if (scenario == 2) {
                                // Two people attempting the same driver in the same poll.
                                for (unsigned i = 0; i < count; ++i)
                                    f->ram.write16(XTR_DRIVER_SELECTED + 2 * (first + i), 2);
                            }
                            if (scenario == 3 || scenario == 4) {
                                // One locked seat, including when another attempts its driver.
                                const auto locked = f->ram.peek16(XTR_DRIVER_SELECTED + first * 2);
                                f->ram.write8(XTR_DRIVER_CONFIRMED + first, 0xff);
                                f->ram.write8(XTR_DRIVER_TAKEN + locked, 0xff);
                                f->ram.write16(XTR_DRIVER_CONFIRMED_COUNT, 1);
                                if (scenario == 4 && count >= 2)
                                    f->ram.write16(XTR_DRIVER_SELECTED + (first + 1) * 2, locked);
                            }
                            if (scenario == 5) {
                                f->ram.write8(XTR_DRIVER_TAKEN, 0x80);
                                f->ram.write8(XTR_DRIVER_TAKEN + 7, 1);
                            }
                        }
                        auto a = original.start(XTR_DRIVER_POLL_ENTRY, sample);
                        auto b = native.start(XTR_DRIVER_POLL_ENTRY, sample);
                        original.run_original(a, [](u32 pc) { return pc == stop; });
                        check(run_native_frame(b, [&](auto* f) { return xtr_driver_input_frame(f, native.memory); }), "Driver poll rejected a valid fixture");
                        b.pc = native.runtime.pop32(b);
                        compare(original, native, a, b, sample++);
                    }
    std::printf("%u driver polls matched\n", sample);
}

void verify_modal(Fixture& original, Fixture& native) {
    unsigned sample = 0;
    for (unsigned role : {0u, 1u, 2u})
        for (const bool already_done : {false, true})
            for (const bool pressed : {false, true})
                for (const u16 link_result : {0, 0xffff}) {
                    for (auto* f : {&original, &native}) {
                        f->seed(sample, 0, 1, role, role != 0);
                        f->ram.write8(XTR_DRIVER_DONE, already_done ? 0xff : 0);
                        f->ram.write32(controls, pressed ? 16 : 0);
                    }
                    auto a = original.start(XTR_DRIVER_MODAL_ENTRY, sample);
                    auto b = native.start(XTR_DRIVER_MODAL_ENTRY, sample);
                    const auto boundary = [](u32 pc) {
                        return xtr_driver_menu_yield(pc) || pc == stop ||
                               pc == send_drivers || pc == receive_drivers || pc == XTR_DRIVER_LEAVE_ENTRY;
                    };
                    bool presented = false, cleaned = false;
                    const bool expect_cleanup = already_done || pressed || (role == 1 && link_result);
                    for (unsigned step = 0; step < 10; ++step) {
                        original.run_original(a, boundary);
                        do {
                            check(run_native_frame(b, [&](auto* f) { return xtr_driver_menu_frame(f, native.memory); }), "Driver modal rejected the fixture");
                        } while (!boundary(b.pc));
                        compare(original, native, a, b, sample);
                        if (a.pc == send_drivers || a.pc == receive_drivers) {
                            // Stub the same transport outcome at both boundaries.
                            if (a.pc == receive_drivers) {
                                a.d[0] = b.d[0] = 0xff770000u | link_result;
                            }
                            a.pc = original.runtime.pop32(a);
                            b.pc = native.runtime.pop32(b);
                        } else if (a.pc == XTR_DRIVER_LEAVE_ENTRY) {
                            original.run_original(a, [](u32 pc) { return pc == free_screen; });
                            xtr_leave_driver_menu(native.memory);
                            sem::logic_flags32(b, 0);
                            b.pc = free_screen;
                            compare(original, native, a, b, sample);
                            // Model the same completed resource release in both versions.
                            a.pc = original.runtime.pop32(a);
                            b.pc = native.runtime.pop32(b);
                            if (a.pc != stop) {
                                original.run_original(a, [](u32 pc) { return pc == stop; });
                                check(run_native_frame(b, [&](auto* f) { return xtr_driver_menu_frame(f, native.memory); }), "Driver modal did not return");
                            }
                            compare(original, native, a, b, sample);
                            cleaned = true;
                            break;
                        } else if (xtr_driver_menu_yield(a.pc)) {
                            if (presented) break;
                            presented = true;
                        }
                    }
                    check(cleaned == expect_cleanup, "Driver modal did not reach the expected final state");
                    ++sample;
                }
    std::printf("%u modal routes matched to the input, link or cleanup boundary\n", sample);
}

void verify_start_grid(Fixture& original, Fixture& native) {
    unsigned cases = 0;
    constexpr u32 mode_entry[] = {0x873a2a, 0x873d1c, 0x873f54, 0x873f92};
    for (u16 mode = 1; mode <= 4; ++mode)
        for (u16 local = 0; local <= 4; ++local)
            for (u16 linked = 0; linked <= 4; ++linked)
                for (u16 opponents : {0, 1, 7, 12, 0xffff})
                    for (unsigned tuning = 0; tuning < 4; ++tuning) {
                        for (auto* f : {&original, &native}) {
                            f->seed(cases, local, linked, linked ? 1 : 0, linked != 0);
                            auto& ram = f->ram;
                            ram.write16(settings, mode);
                            ram.write16(settings + 2, static_cast<u16>(cases % 3));
                            ram.write8(settings + 9, tuning & 1 ? 0x80 : 0);
                            ram.write16(settings + 10, local);
                            ram.write16(settings + 12, linked);
                            ram.write16(settings + 14, opponents);
                            ram.write8(settings + 0x67, tuning & 2 ? 0x80 : 0);
                            for (unsigned i = 0; i < XTR_DRIVER_COUNT * XTR_DRIVER_ROSTER_BYTES; ++i)
                                ram.write8(XTR_DRIVER_ROSTER + i, static_cast<u8>(cases * 7u + i));
                            for (unsigned i = 0; i < XTR_DRIVER_COUNT * XTR_DRIVER_TUNING_BYTES; ++i) {
                                ram.write8(XTR_DRIVER_TUNING + i, static_cast<u8>(cases + i * 17u));
                                ram.write8(XTR_DRIVER_PRESETS + i, static_cast<u8>(cases + i * 59u));
                            }
                            for (unsigned i = 0; i < XTR_DRIVER_COUNT * 2u; ++i)
                                ram.write8(XTR_DRIVER_GRID + i, 0xdd);
                        }
                        auto a = original.start(XTR_DRIVER_START_GRID_ENTRY, cases);
                        auto b = native.start(XTR_DRIVER_START_GRID_ENTRY, cases);
                        const u32 target = mode_entry[mode - 1];
                        original.run_original(a, [target](u32 pc) { return pc == target; });
                        check(run_native_frame(b, [&](auto* f) { return xtr_start_driver_grid(f, native.memory); }), "C rejected an original grid fixture");
                        compare(original, native, a, b, cases);
                        const auto same = [&](u32 address, unsigned bytes) {
                            for (unsigned i = 0; i < bytes; ++i) {
                                if (original.ram.peek8(address + i) == native.ram.peek8(address + i)) continue;
                                std::fprintf(stderr, "Grid fixture %u RAM differs at %06x\n", cases, address + i);
                                throw std::runtime_error("Opening grid writes differ");
                            }
                        };
                        same(settings, 0x6a);
                        same(XTR_DRIVER_ROSTER, XTR_DRIVER_COUNT * XTR_DRIVER_ROSTER_BYTES);
                        same(XTR_DRIVER_TUNING, XTR_DRIVER_COUNT * XTR_DRIVER_TUNING_BYTES);
                        same(XTR_DRIVER_GRID, 2 * XTR_DRIVER_COUNT);
                        ++cases;
                    }
    std::printf("%u opening grids matched roster, tuning and dispatch state\n", cases);
}

void verify_frontend_inputs(Fixture& original) {
    constexpr u32 map_address = 0x877eea, packed_address = 0x878b36;
    unsigned cases = 0;
    for (unsigned layout = 0; layout < 4; ++layout)
        for (unsigned pad = 0; pad < 32; ++pad)
            for (unsigned held = 0; held < 32; ++held) {
                XtrInputFrame frame{};
                std::array<u8, XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS> map{};
                constexpr u8 layouts[][4] = {{1, 0, 2, 2}, {0, 1, 3, 4}, {2, 4, 3, 1}, {4, 3, 0, 2}};
                // No opposite axes on JOY0/1. Parallel devices expose raw wires.
                frame.port[0] = static_cast<u16>((pad & 8 ? pad & ~4u : pad) & (pad & 2 ? ~1u : ~0u));
                frame.port[1] = static_cast<u16>(frame.port[0] ^ 16);
                frame.port[2] = static_cast<u16>(pad | 32u);
                frame.port[3] = static_cast<u16>((pad ^ 7) | 64u);
                for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i) original.sampled_pads[i] = frame.port[i];
                unsigned latch = 0;
                for (unsigned action = 0; action < XTR_CONTROL_ACTIONS; ++action)
                    if (held & (1u << action)) {
                        frame.key[0x10 + action] = 1;
                        original.ram.write8(0x8768c8 + latch++, static_cast<u8>(0x10 + action));
                    }
                while (latch < 8) original.ram.write8(0x8768c8 + latch++, 0xff);
                for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i) {
                    auto* record = map.data() + i * XTR_CONTROL_BYTES;
                    record[0] = layouts[layout][i];
                    if (record[0] == 2) {
                        for (unsigned action = 0; action < XTR_CONTROL_ACTIONS; ++action)
                            record[4 + action] = static_cast<u8>(0x10 + (action + i) % XTR_CONTROL_ACTIONS);
                    }
                }
                for (unsigned i = 0; i < map.size(); ++i) original.ram.write8(map_address + i, map[i]);
                auto cpu = original.start(0x86dcfc, cases);
                original.run_original(cpu, [](u32 pc) { return pc == stop; });
                check(original.ram.peek32(packed_address) == xtr_sample_frontend_players(map.data(), &frame),
                      "Packed frontend player controls differ");
                ++cases;
            }
    std::printf("%u frontend player input samples matched\n", cases);
}

void verify_player_count(Fixture& original, Fixture& native) {
    unsigned cases = 0;
    const u32 entries[] = {0x86e68e, 0x86e6a4, 0x86e6b8, 0x86e6cc};
    for (u16 count = 1; count <= 4; ++count)
        for (u16 adjust : {0, 1, 0xffff})
            for (u8 role : {0, 1, 2})
                for (bool link : {false, true}) {
                    for (auto* f : {&original, &native}) {
                        f->seed(cases, 0, 1, role, link);
                        f->ram.write16(0x876a76, adjust);
                        f->ram.write16(0x876894, 2);
                        f->ram.write8(0x876a7a, 0);
                        for (auto a : {0x87702e, 0x877038, 0x877052}) f->ram.write8(a, 0xaa);
                    }
                    auto a = original.start(entries[count - 1], cases);
                    auto b = native.start(entries[count - 1], cases);
                    original.run_original(a, [](u32 pc) { return pc == stop || pc == 0x86e486; });
                    const auto action = run_native_frame(b, [&](auto* f) { return xtr_player_count_frame(f, native.memory, count); });
                    if (action == XTR_PLAYERS_OPEN_MODES) {
                        native.runtime.push32(b, 0x86e73c);
                        b.pc = 0x86e486;
                    } else b.pc = native.runtime.pop32(b);
                    compare(original, native, a, b, cases);
                    check(original.ram.peek32(settings + 10) == native.ram.peek32(settings + 10),
                          "Player count differs");
                    for (auto address : {0x876a7a, 0x87702e, 0x877038, 0x877052})
                        check(original.ram.peek8(address) == native.ram.peek8(address), "Player menu flags differ");
                    ++cases;
                }
    std::printf("%u player-count choices matched\n", cases);
}

void verify_arena_menu(Fixture& original, Fixture& native) {
    const auto same = [&](u32 address, u32 bytes) {
        for (u32 i = 0; i < bytes; ++i)
            check(original.ram.peek8(address + i) == native.ram.peek8(address + i), "Arena menu state differs");
    };
    unsigned cases = 0;
    for (u16 limit : {4, 5, 6, 18, 49, 50, 51, 0x7fff})
        for (u16 step : {0, 1, 2, 0xffff, 0xfffe}) {
            for (auto* f : {&original, &native}) {
                f->ram.write16(XTR_ARENA_LIMIT, limit);
                f->ram.write16(XTR_MENU_OPTION_STEP, step);
            }
            auto a = original.start(0x86f04a, cases++);
            original.run_original(a, [](u32 pc) { return pc == stop; });
            const auto adjustment = xtr_adjust_arena_limit(native.memory);
            check(adjustment.limit == (a.d[1] & 0xffffu), "Arena limit result differs");
            same(XTR_ARENA_LIMIT, 2);
        }
    for (u16 limit : {5, 9, 10, 23, 49, 50, 0x7fff}) {
        for (auto* f : {&original, &native}) f->ram.write16(XTR_ARENA_LIMIT, limit);
        auto a = original.start(0x86f09e, limit);
        original.run_original(a, [](u32 pc) { return pc == stop; });
        const auto caption = xtr_arena_limit_caption(native.memory);
        check(a.a[0] == caption, "Arena limit caption address differs");
        same(caption, 10);
    }
    for (u16 step : {0, 1, 0xffff}) {
        for (auto* f : {&original, &native}) {
            f->ram.write16(XTR_MENU_OPTION_STEP, step);
            f->ram.write16(XTR_DRIVER_SETTINGS + 0xe, 7);
            f->ram.write8(0x876a7a, 0);
            f->ram.write16(0x876894, 2);
        }
        auto a = original.start(0x86f022, step);
        original.run_original(a, [](u32 pc) { return pc == stop; });
        check(xtr_begin_arena_selection(native.memory) == (step == 0), "Arena launch selection differs");
        same(XTR_DRIVER_SETTINGS + 0xe, 2);
        same(0x876a7a, 1);
        same(0x876894, 2);
    }
    for (bool arena : {false, true}) {
        auto a = original.start(arena ? 0x873a04 : 0x8739de, arena);
        original.run_original(a, [](u32 pc) { return pc == stop; });
        xtr_seed_course_picker(native.memory);
        same(0x87854a, 0x10);
        a = original.start(arena ? 0x873fa2 : 0x873f7c, arena);
        original.run_original(a, [](u32 pc) { return pc == stop; });
        check(a.a[1] == xtr_reopen_course_picker(native.memory, arena), "Picker repeat sequence differs");
        same(0x878544, 6);
        same(0x87856b, 1);
    }
    std::printf("%u arena limit adjustments, seven captions and both course picker handoffs matched\n", cases);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored FrontEnd.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify_setup(original, native);
        verify_polls(original, native);
        verify_modal(original, native);
        verify_start_grid(original, native);
        verify_frontend_inputs(original);
        verify_player_count(original, native);
        verify_arena_menu(original, native);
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
