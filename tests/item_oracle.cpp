#include "blocks.hpp"
#include "native_frame_oracle.hpp"
#include "race_driving.h"
#include "program_image.hpp"
#include "race_items_abi.hpp"
#include "race_item_contact_abi.hpp"
#include "race_random.h"
#include "amiga_recomp/fragment_68020.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 car = 0x8e16da, deck = 0x13100, stack = 0x14000, dispatch = 0x9161e2;
constexpr u32 seed = 0x91cd88, cue = 0x9202b0, field = 0x8e14b6, marker = 0x903b1a;
constexpr u32 primary = 0x9032d4, shots = 0x90355a, sprite_last = 0x9047e4, shot_last = shots - 2, scratch = 0x917d82;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrEffectMemory memory{
        &ram,
        [](void* opaque, u32 address, u32 bytes) {
            auto& ram = *static_cast<GuestMemory*>(opaque);
            auto* first = ram.host_ptr(address);
            check(first && ram.host_ptr(address + bytes - 1) == first + bytes - 1, "Noncontiguous item fixture");
            return first;
        },
        0x8e2d7c, 0x908000, 0x8e38bc,
    };
    std::array<u32, 25> targets{};
    std::array<u8, 32> roll_delays{};

    explicit Fixture(const xtr::ProgramImage& image) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        ram.write32(0x8e154a, memory.decay_sprite_bank);
        for (unsigned i = 0; i < targets.size(); ++i) targets[i] = ram.read32(dispatch + 4 * i);
        for (unsigned i = 0; i < roll_delays.size(); ++i) roll_delays[i] = ram.read8(0x903afa + i);
    }

    void initialize(unsigned sample, unsigned sprites = 0) {
        std::fill_n(ram.host_ptr(car), 4 * 0xe2, 0x45);
        std::fill_n(ram.host_ptr(primary), sprite_last + 2 - primary, 0x57);
        ram.write32(car + 0xba, deck);
        ram.write16(car + 0x32, 0);
        ram.write16(car + 0x64, sample % 2 ? 0xf1a2 : 0x0abd);
        ram.write32(car + 0x6c, 0x1000ef01);
        ram.write32(car + 0x70, 0x30008410);
        ram.write16(car + 0x7e, 37);
        write_ram16_68020(runtime, car + 0x5d, static_cast<u16>((sample * 143 % 720) * 4));
        ram.write32(field, 2000);
        ram.write16(0x8e1540, sample % 2 ? 0x8000 : 0);
        ram.write16(0x8e1f9e, static_cast<u16>(sample % 9 + 1));
        ram.write16(car + 0xae, static_cast<u16>(sample % 11));
        ram.write32(seed, 0x4b62b32au + 11121u * sample);
        ram.write8(cue, 0xa8);
        ram.write32(scratch, 0x10940018);
        ram.write32(scratch + 4, 0x3000f810);
        ram.write32(scratch + 8, 0);
        ram.write16(marker, sample % 3 == 0 ? 0xffff : static_cast<u16>(sample % 3 - 1));
        for (unsigned i = 0; i < 39; ++i) {
            const auto iroll = static_cast<u8>(sample % 2 || i > 31 ? (sample + i) % 19 + 1 : 7);
            ram.write8(deck + i, iroll);
        }
        for (unsigned i = 0; i < XTR_PRIMARY_SPRITES; ++i)
            ram.write16(primary + i * XTR_EFFECT_OBJECT_BYTES + 2, i < sprites ? 543 : 0xffff);
        for (unsigned i = 0; i < XTR_PROJECTILE_SLOTS; ++i)
            ram.write16(shots + i * XTR_PROJECTILE_BYTES, i < sprites ? 2 : 0);
        check(ram.load(0x903afa, roll_delays.data(), roll_delays.size()), "Could not load original roll timing");
        ram.write16(sprite_last, static_cast<u16>(sprites - 1));
        ram.write16(shot_last, static_cast<u16>(sprites - 1));
    }

    void run_original(u32 entry, M68kState& cpu, bool selection) {
        cpu.pc = entry;
        for (unsigned i = 0; i < 4096; ++i) {
            if (cpu.pc == xtr::item_steering || cpu.pc == xtr::item_forced_motion ||
                (i && selection && std::ranges::find(targets, cpu.pc) != targets.end()))
                return;
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original item step exceeded its instruction bound");
    }

    bool run_native(u32 entry, M68kState& cpu) {
        switch (entry) {
        case 0x915646: case 0x916246:
            return run_native_frame(cpu, [&](auto* frame) { return xtr_drive_select_item(frame, memory, entry == 0x916246); });
        case 0x9161be:
            return run_native_frame(cpu, [&](auto* frame) { return xtr_drive_redraw_item(frame, memory); });
        case 0x915c3e: return xtr::fire_item_volley(cpu, memory, 7);
        case 0x915d36: return xtr::fire_item_volley(cpu, memory, 16);
        case 0x9157da: return xtr::fire_item_volley(cpu, memory, 19);
        case 0x916162: return xtr::fire_item_volley(cpu, memory, 20);
        case 0x91597a: case 0x915ae6: case 0x9156e6: case 0x915b86:
        case 0x915bc0: case 0x91576a: case 0x9158f6: case 0x915df8:
            return xtr::fire_single_item(cpu, memory, static_cast<u16>(cpu.d[3]));
        case 0x9159dc: return xtr::fire_homing_item(cpu, memory);
        case 0x915e44: return xtr::tick_planted_item(cpu, memory);
        case 0x9160c0: return xtr::start_timed_item(cpu, memory, 5);
        case 0x916082: return xtr::start_timed_item(cpu, memory, 6);
        case 0x916130: return xtr::start_timed_item(cpu, memory, 8);
        case 0x91601c: xtr::start_item_jump(cpu, memory); return true;
        case 0x9160f0: xtr::tick_item_jump(cpu, memory); return true;
        case 0x91603e: xtr::start_held_marker(cpu, memory); return true;
        default: throw std::runtime_error("Unexpected item entry");
        }
    }
};

void compare(Fixture& original, Fixture& native, u32 entry, unsigned sample, u16 item, u8 input, bool selection) {
    M68kState expected{};
    for (unsigned i = 0; i < 8; ++i) {
        expected.d[i] = 0x8180f17bu + i * 0x110192u + sample;
        expected.a[i] = 0x11ee00 + 4 * i;
    }
    expected.a[4] = car;
    expected.a[5] = primary;
    expected.a[7] = stack;
    xtr::effect_word(expected.d[3], item);
    expected.d[6] = (expected.d[6] & 0xffffff00u) | input;
    expected.set_ccr(static_cast<u8>(sample & 31u));
    M68kState actual = expected;
    original.run_original(entry, expected, selection);
    check(native.run_native(entry, actual), "Native item step rejected a valid fixture");
    const std::array regions{
        std::pair{primary, sprite_last + 2 - primary}, std::pair{car, 4u * 0xe2}, std::pair{scratch, 12u},
        std::pair{seed, 4u}, std::pair{cue, 1u},
    };
    for (const auto [address, size] : regions)
        for (u32 i = 0; i < size; ++i) {
            const auto first = original.ram.read8(address + i), second = native.ram.read8(address + i);
            if (first == second) continue;
            std::fprintf(stderr, "Item entry %06x case %u at %06x has %02x, expected %02x\n",
                         entry, sample, address + i, second, first);
            throw std::runtime_error("Item RAM differs");
        }
    for (unsigned i = 0; i < 8; ++i) {
        if (expected.d[i] == actual.d[i] && expected.a[i] == actual.a[i]) continue;
        std::fprintf(stderr, "Item entry %06x case %u register %u D/A %08x/%08x, expected %08x/%08x\n",
                     entry, sample, i, actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
        throw std::runtime_error("Item registers differ");
    }
    if (expected.pc != actual.pc || expected.ccr() != actual.ccr()) {
        std::fprintf(stderr, "Item entry %06x case %u PC/CCR %06x/%02x, expected %06x/%02x\n",
                     entry, sample, actual.pc, actual.ccr(), expected.pc, expected.ccr());
        throw std::runtime_error("Item continuation differs");
    }
}

void check_selection(Fixture& original, Fixture& native) {
    unsigned sample = 0, staged = 0, held = 0, retries = 0;
    for (const u32 entry : {0x915646u, 0x916246u, 0x9161beu})
        for (const u16 state : {0, 1, 8, 11, 16, 20, 21, 22, 23, 24, 65535})
            for (const u16 timer : {0, 1, 23, 0x8000})
                for (const u16 rolls : {0, 1, 2, 15})
                    for (const u8 key : {0, 1, 16, 32, 48}) {
                        for (auto* fixture : {&original, &native}) {
                            fixture->initialize(sample);
                            fixture->ram.write16(car + 0x20, state);
                            fixture->ram.write16(car + 0x22, timer);
                            fixture->ram.write16(car + 0x24, rolls);
                            fixture->ram.write16(car + 0x26, 16);
                            fixture->ram.write16(car + 0x2c, 7);
                        }
                        auto single_draw = original.ram.read32(seed);
                        xtr_race_random(&single_draw, 39);
                        const auto old_seed = original.ram.read32(seed);
                        compare(original, native, entry, sample++, state, key, true);
                        const auto new_seed = original.ram.read32(seed);
                        if (state == 22 && !timer && entry != 0x9161be) {
                            staged += rolls == 1 && original.ram.read16(car + 0x22) == 15;
                            held += !rolls && original.ram.read16(car + 0x20) == 16;
                        }
                        retries += new_seed != old_seed && new_seed != single_draw;
                    }
    check(staged && held && retries, "Selection cases missed a repeated draw, staging or a held item");
    std::printf("%u selection steps matched (%u staged rolls, %u held results, %u repeated draws)\n",
                sample, staged, held, retries);
}

void check_activation(Fixture& original, Fixture& native) {
    unsigned sample = 0, partial = 0, refused = 0, shots_fired = 0, placed = 0, waypoint = 0;
    for (const unsigned item : {1, 2, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 19, 20, 23})
        for (const unsigned sprites : {0, 36, 37, 38, 39, 40})
            for (const u32 old_clock : {1949u, 1950u, 1951u, 1999u, 2000u, 0xffffffffu})
                for (const u16 mode : {0, 12}) {
                    for (auto* fixture : {&original, &native}) {
                        fixture->initialize(sample, sprites);
                        fixture->ram.write16(car + 4, mode);
                        fixture->ram.write16(car + 0x20, static_cast<u16>(item));
                        fixture->ram.write16(car + 0x2c, static_cast<u16>(item));
                        fixture->ram.write32(car + 0x22, old_clock);
                    }
                    compare(original, native, original.targets[item], sample++, static_cast<u16>(item), 48, false);
                    if (item == 7 || item == 16 || item == 19) {
                        const auto count = static_cast<u16>(original.ram.read16(shot_last) + 1u) - sprites;
                        refused += count == 0;
                        partial += count && count < (item == 7 ? 4 : 3);
                        shots_fired += count;
                    }
                    if (sprites < 40 && (item == 2 || item == 12)) {
                        check(original.ram.read32(shots + sprites * XTR_PROJECTILE_BYTES + 24) == 0xffffffffu,
                              "Waypoint launch missed its initial distance");
                        ++waypoint;
                    }
                    if (sprites < 40 && (item == 9 || item == 17)) {
                        check(original.ram.read16(primary + sprites * XTR_EFFECT_OBJECT_BYTES) == item,
                              "Placed item was not initialized");
                        ++placed;
                    }
                }
    check(shots_fired && refused && partial, "Volley cases missed a successful, partial or refused shot");
    std::printf("%u activation steps matched (%u volley shots, %u partial, %u refused)\n",
                sample, shots_fired, partial, refused);
    check(placed && waypoint, "Single-item cases missed placement or waypoint initialization");
    std::printf("%u waypoint launches and %u placements matched\n", waypoint, placed);
}

void check_homing_launch(Fixture& original, Fixture& native) {
    unsigned sample = 0, ranked = 0, arena = 0, refused = 0;
    constexpr std::array shifts{
        std::pair{0, -132}, std::pair{0, 180}, std::pair{424, 0}, std::pair{-424, 0},
        std::pair{200, -300}, std::pair{-350, 530}, std::pair{411, 1}, std::pair{1, -491},
    };
    for (unsigned race : {0, 1})
        for (const unsigned sprites : {0, 39, 40})
            for (const u16 rank : {1, 2, 3, 4})
                for (const auto [dx, dz] : shifts) {
                    for (auto* fixture : {&original, &native}) {
                        fixture->initialize(sample, sprites);
                        auto& ram = fixture->ram;
                        ram.write16(0x8e1540, race ? 0x8000 : 0);
                        ram.write16(0x8e1422, 4);
                        ram.write16(car + 0xaa, rank);
                        ram.write16(car + 0x7e, 0); // Use the supplied axis or diagonal exactly.
                        const u32 x = ram.read32(car + 0x6c), z = ram.read32(car + 0x70);
                        for (unsigned i = 0; i < 4; ++i)
                            ram.write32(0x8e1efa + 4 * i, ((i + 1) % 4 + 1) << 16);
                        for (unsigned i = 1; i < 4; ++i) {
                            const u32 address = car + 0xe2 * i;
                            const u32 multiple = i == 2 && sample % 2 ? 1 : i;
                            ram.write32(address + 0x6c, x + 65536u * multiple * static_cast<u32>(dx));
                            ram.write32(address + 0x70, z + 65536u * multiple * static_cast<u32>(dz));
                        }
                    }
                    compare(original, native, original.targets[3], sample++, 3, 48, false);
                    if (sprites == 40) {
                        ++refused;
                    } else {
                        const u32 target = car + 0xe2 * (race ? 1 : rank == 1 ? 2 : rank - 1);
                        check(original.ram.read32(shots + sprites * XTR_PROJECTILE_BYTES + 12) == target,
                              "Homing did not use ranked or closest-car selection");
                        ranked += !race;
                        arena += race;
                    }
                }
    std::printf("%u homing launches matched (%u ranked, %u arena, %u refused)\n", sample, ranked, arena, refused);
}

void check_planted_detonation(Fixture& original, Fixture& native) {
    unsigned sample = 0, held = 0, partial = 0, complete = 0;
    for (const unsigned sprites : {1, 36, 38, 39, 40})
        for (const u32 previous : {1999u, 1998u, 0xffffffffu})
            for (const u16 z : {12, 1210, 65535}) {
                const u32 planted = shots + (sprites - 1) * XTR_PROJECTILE_BYTES;
                const u32 sprite = primary + (sprites - 1) * XTR_EFFECT_OBJECT_BYTES;
                for (auto* fixture : {&original, &native}) {
                    fixture->initialize(sample, sprites);
                    auto& ram = fixture->ram;
                    ram.write16(car + 0x20, 18);
                    ram.write16(car + 0x2c, 0xffef);
                    ram.write32(car + 0x22, previous);
                    ram.write32(car + 0x28, planted);
                    ram.write16(planted, 17);
                    ram.write32(planted + 2, sprite);
                    ram.write16(sprite, 17);
                    ram.write16(sprite + 2, 727);
                    ram.write16(sprite + 4, z);
                    ram.write16(primary + 40 * XTR_EFFECT_OBJECT_BYTES + 2, 0xffff);
                    if (previous == 0xffffffffu) ram.write32(field, 0); // Consecutive across wrap.
                }
                compare(original, native, original.targets[18], sample++, 18, 48, false);
                if (previous == 1998) {
                    const unsigned spawned = std::min(5u, 41u - sprites);
                    const u32 first = primary + (sprites - 1) * XTR_EFFECT_OBJECT_BYTES;
                    check(original.ram.read16(first) == 25, "Detonation center was missing");
                    check(original.ram.read16(shot_last) == sprites - 2 + spawned, "Incorrect detonation size");
                    partial += spawned < 5;
                    complete += spawned == 5;
                } else {
                    check(original.ram.read16(planted) == 17, "Continuous Fire detonated the planted item");
                    ++held;
                }
            }
    std::printf("%u planted-item updates matched (%u held, %u partial detonation, %u complete)\n",
                sample, held, partial, complete);
}

void check_recovery_item_clear(Fixture& original, Fixture& native) {
    constexpr u32 entry = 0x917ddc, done = 0x17800, presets = 0x8e1592;
    unsigned samples = 0, normal = 0, handling = 0, markers = 0, partial = 0, complete = 0;
    for (const u16 current : {0, 3, 17, 0xfffe, 0xfffa, 0xfffb, 0xfff2, 0xffef})
        for (const unsigned sprites : {1u, 36u, 37u, 38u, 39u, 40u})
            for (const u16 z : {0, 12, 1210, 65520, 65535}) {
                const u32 planted = shots + (sprites - 1) * XTR_PROJECTILE_BYTES;
                const u32 art = primary + (sprites - 1) * XTR_EFFECT_OBJECT_BYTES;
                const u16 setup = static_cast<u16>(samples % 7);
                for (auto* fixture : {&original, &native}) {
                    fixture->initialize(samples, sprites);
                    auto& ram = fixture->ram;
                    ram.write16(car + 0x20, 23);
                    ram.write16(car + 0x2c, current);
                    ram.write16(car + 0x30, setup);
                    ram.write16(presets + 44u * setup, static_cast<u16>(samples & 1u ? 0x88f0 : 68));
                    ram.write16(car + 0x40, 5);
                    ram.write16(marker, 2);
                    ram.write32(car + 0x28, planted);
                    ram.write16(planted, 17);
                    ram.write32(planted + 2, art);
                    ram.write16(art, 17);
                    ram.write16(art + 2, 728);
                    ram.write16(art + 4, z);
                    ram.write16(primary + 40 * XTR_EFFECT_OBJECT_BYTES + 2, 0x652a);
                }
                M68kState expected{};
                for (unsigned i = 0; i < 8; ++i) {
                    expected.d[i] = 0x97162f45u + i * 0x34ad1u + samples;
                    expected.a[i] = 0xb46780u + i * 0x829u;
                }
                expected.a[4] = car;
                expected.a[7] = stack;
                expected.set_ccr(static_cast<u8>(samples));
                expected.pc = entry;
                auto actual = expected;
                original.runtime.push32(expected, done);
                native.runtime.push32(actual, done);
                for (unsigned i = 0; i < 4096 && expected.pc != done; ++i) original.runtime.step_block(expected);
                check(xtr::clear_recovery_item(actual, native.memory), "Native rejected valid recovery item state");
                actual.pc = native.runtime.pop32(actual);
                if (expected.pc != done || actual.pc != expected.pc) {
                    std::fprintf(stderr, "Recovery item %04x for %u sprites returned %06x, original stopped at %06x\n",
                                 current, sprites, actual.pc, expected.pc);
                    throw std::runtime_error("Recovery item clear returned incorrectly");
                }
                if (expected.ccr() != actual.ccr()) {
                    std::fprintf(stderr, "Recovery item %04x for %u sprites at z=%u: CCR %02x expected %02x\n",
                                 current, sprites, z, actual.ccr(), expected.ccr());
                    throw std::runtime_error("Recovery item flags differ");
                }
                for (unsigned i = 0; i < 8; ++i)
                    check(expected.d[i] == actual.d[i] && expected.a[i] == actual.a[i], "Recovery item registers differ");

                for (const auto [base, size] : {std::pair{car, 0xe2u}, std::pair{primary, sprite_last + 2 - primary},
                                               std::pair{marker, 4u}, std::pair{scratch, 12u}, std::pair{cue, 2u}}) {
                    const auto e = original.ram.host_ptr(base), a = native.ram.host_ptr(base);
                    const auto diff = std::mismatch(e, e + size, a);
                    if (diff.first == e + size) continue;
                    std::fprintf(stderr, "Recovery item %04x sample %u RAM %06x has %02x expected %02x\n",
                                 current, samples, base + static_cast<u32>(diff.first - e), *diff.second, *diff.first);
                    throw std::runtime_error("Recovery item RAM differs");
                }
                check(!original.ram.read16(car + 0x2c) && !original.ram.read16(car + 0x20),
                      "Original fixture did not clear the item and its state");
                if (current == 0xffef) {
                    const unsigned spawned = std::min(5u, 41u - sprites);
                    check(original.ram.read16(art) == 25 && original.ram.read16(shot_last) == sprites - 2 + spawned &&
                          original.ram.read8(car + 0xb4) == 0x45 && original.ram.read8(cue) == 20,
                          "Forced detonation did not retain its original burst and cue behavior");
                    check(original.ram.read16(primary + 40 * XTR_EFFECT_OBJECT_BYTES + 2) == 0x652a,
                          "Forced detonation installed a manual-fire boundary");
                    partial += spawned < 5;
                    complete += spawned == 5;
                } else if (current == 0xfffa || current == 0xfffb) {
                    check(original.ram.read16(car + 0x40) == original.ram.read16(presets + setup * 44), "Handling restore missing");
                    ++handling;
                } else if (current == 0xfff2) {
                    check(original.ram.read16(marker) == 0xffff, "Marker owner remained after recovery");
                    ++markers;
                } else ++normal;
                ++samples;
            }
    std::printf("%u recovery item clears matched (%u ordinary, %u handling restores, %u markers, %u partial and %u full bursts)\n",
                samples, normal, handling, markers, partial, complete);
}

void run_original_contact(Fixture& fixture, M68kState& cpu) {
    constexpr std::array<u32, 7> exits{0x914666, 0x914702, 0x91479e, 0x9147e8, 0x91486a, 0x914906, 0x914a16};
    for (unsigned i = 0; i < 768; ++i) {
        if (std::ranges::find(exits, cpu.pc) != exits.end()) return;
        fixture.runtime.step_block(cpu);
    }
    throw std::runtime_error("Original primary contact exceeded its scan bound");
}

void check_primary_contact(Fixture& original, Fixture& native) {
    constexpr u32 art = 0x16000;
    unsigned sample = 0, hit = 0, miss = 0, resumed = 0;
    for (const u32 entry : {0x9145c4u, 0x9145ceu, 0x914618u})
        for (unsigned setup = 0; setup < 10; ++setup)
            for (const u16 width : {4, 16, 31, 65535})
                for (const u16 kind : {1, 4, 9, 12, 15, 17, 25, 26}) {
                    if (setup == 0 && entry == 0x9145ce) continue;
                    const u16 car_x = setup == 9 ? 0x7ffe : 600, car_z = 800;
                    for (auto* fixture : {&original, &native}) {
                        fixture->initialize(sample);
                        auto& ram = fixture->ram;
                        ram.write16(car + 0x78, setup == 5 ? 120 : 30);
                        ram.write16(car + 0x80, 26);
                        ram.write16(art, width);
                        ram.write16(art + 2, 22);
                        const u16 first_x = setup == 1 || setup == 7 ? car_x + 40 :
                                            setup == 3 ? car_x + 18 : setup == 9 ? 0xfffe : car_x;
                        const u16 first_z = setup == 2 ? car_z - 42 : setup == 3 ? car_z - 18 : car_z;
                        const u16 height = setup == 4 ? 94 : 8;
                        for (unsigned i = 0; i < 4; ++i) {
                            const u32 sprite = primary + 16 * i;
                            ram.write16(sprite, kind);
                            ram.write32(sprite + 8, art);
                            ram.write16(sprite + 2, i == 0 ? first_x : i == 1 || i == 2 ? 0 : car_x);
                            ram.write16(sprite + 4, i == 0 ? first_z : car_z);
                            ram.write16(sprite + 6, i == 0 ? height : 8);
                        }
                        ram.write16(sprite_last, setup == 0 ? 0xffff : setup == 7 ? 1 : 0);
                    }
                    M68kState actual{};
                    for (unsigned i = 0; i < 8; ++i) {
                        actual.d[i] = 0x37150000u + 0x10001u * i + sample;
                        actual.a[i] = 0x822100u + 4u * i;
                    }
                    actual.pc = entry;
                    actual.a[1] = primary;
                    actual.a[3] = sample % 2 ? 12 : 15;
                    actual.a[4] = car;
                    actual.a[7] = stack;
                    xtr::effect_word(actual.d[2], car_x);
                    xtr::effect_word(actual.d[3], car_z);
                    xtr::effect_word(actual.d[4], 25);
                    xtr::effect_word(actual.d[7], setup == 7 ? 1 : 0);
                    actual.set_ccr(static_cast<u8>(sample & 31u));
                    M68kState expect = actual;
                    run_original_contact(original, expect);
                    check(xtr::primary_item_contact(actual, native.memory, entry), "Native scan rejected a valid fixture");
                    if (expect.pc != actual.pc || expect.ccr() != actual.ccr()) {
                        std::fprintf(stderr, "Primary scan %06x setup %u art %u PC/CCR %06x/%02x, expected %06x/%02x\n",
                                     entry, setup, width, actual.pc, actual.ccr(), expect.pc, expect.ccr());
                        throw std::runtime_error("Primary scan continuation differs");
                    }
                    for (unsigned i = 0; i < 8; ++i) {
                        if (expect.d[i] == actual.d[i] && expect.a[i] == actual.a[i]) continue;
                        std::fprintf(stderr, "Primary scan %06x setup %u register %u D/A %08x/%08x, expected %08x/%08x\n",
                                     entry, setup, i, actual.d[i], actual.a[i], expect.d[i], expect.a[i]);
                        throw std::runtime_error("Primary scan registers differ");
                    }
                    ++sample;
                    if (expect.pc == xtr::item_contact_end) ++miss;
                    else {
                        ++hit;
                        resumed += entry == 0x914618;
                    }
                }
    check(hit && miss && resumed, "Primary scan cases missed contact, miss or resumption");
    std::printf("%u primary contact cases matched (%u hits, %u misses, %u hits after resuming)\n",
                sample, hit, miss, resumed);
}

constexpr u32 transient = 0x903b1e, transient_last = 0x9047e6, controller_last = 0x904482,
              controller_base = 0x904484, arena_goal = 0x90fa18, arena_finished = 0x90fa10,
              notice_address = 0x9217c9, armed_audio = 0x920300;

enum HitScenario {
    COURSE_HIT, PROTECTED, EARLY_SELF, ARMED_SELF, CAP, CREDIT, WARN_DISABLED, WARN_NO_SAMPLE, WARNING,
    WIN_LOCKED, WIN_OPEN, WRAP_TOTAL, HIT_SCENARIOS,
};

struct OpenArenaFinish {};

void initialize_item_response(Fixture& fixture, u32 entry, unsigned sample, HitScenario scenario, bool full) {
    fixture.initialize(sample, 1);
    auto& ram = fixture.ram;
    const bool self = scenario == EARLY_SELF || scenario == ARMED_SELF;
    const u32 owner = self ? car : car + 0xe2;
    ram.write32(shots + 30, owner);
    ram.write16(shots + 34, scenario == EARLY_SELF ? 0 : 0xffff);
    ram.write32(primary + 12, entry == 0x9147e8 ? owner : shots);
    ram.write16(primary + 6, scenario == EARLY_SELF ? 2 : 0);
    ram.write16(car + 0x5a, 366);
    ram.write16(car + 0x32, 2);
    ram.write16(car + 0x2c, scenario == PROTECTED ? 0xfffb : 0x0330);
    ram.write16(0x8e1540, scenario == COURSE_HIT ? 0 : 0x8000);
    ram.write16(0x90fb20, sample % 2 ? 1 : 0);
    ram.write16(car + 2, static_cast<u16>(sample % 3));
    ram.write16(car + 0x30, 2);
    ram.write16(owner + 0x2c, self && scenario != PROTECTED ? 0x0330 : ram.read16(owner + 0x2c));
    ram.write8(owner + 0xd2, scenario == CAP ? 99 : scenario == WRAP_TOTAL ? 0xff : 17);
    const u16 total = scenario == WIN_OPEN || scenario == WIN_LOCKED ? 8 :
                      scenario >= WARN_DISABLED && scenario <= WARNING ? 7 : scenario == WRAP_TOTAL ? 0xffff : 2;
    ram.write16(owner + 0xe0, total);
    ram.write16(arena_goal, 9);
    ram.write16(arena_finished, scenario == WIN_LOCKED ? 1 : 0);
    ram.write16(transient_last, full ? XTR_TRANSIENT_SPRITES - 1 : 0xffff);
    ram.write16(controller_last, full ? 0 : 0xffff);
    for (unsigned i = 0; i < XTR_TRANSIENT_SPRITES; ++i)
        ram.write16(transient + i * XTR_EFFECT_OBJECT_BYTES + 2, full ? 714 : 0xffff);
    for (unsigned i = 0; i < XTR_TRANSIENT_SLOTS; ++i)
        ram.write32(controller_base + i * XTR_TRANSIENT_BYTES + 2, 0);
    if (full) ram.write32(controller_base + 2, transient);
    ram.write8(armed_audio, scenario == WARN_DISABLED ? 0 : 1);
    ram.write8(cue + 1, 0x38);
    ram.write32(0x9217de, scenario == WARN_NO_SAMPLE ? 0 : 0x916000);
    std::fill_n(ram.host_ptr(notice_address), 12, 0x53);
}

bool run_original_item_response(Fixture& fixture, M68kState& cpu, bool open) {
    for (unsigned i = 0; i < 1536; ++i) {
        if (cpu.pc == xtr::item_contact_end || cpu.pc == 0x914618) return false;
        if (open && cpu.pc == 0x9134a0) return true;
        fixture.runtime.step_block(cpu);
    }
    throw std::runtime_error("Original item response exceeded its instruction bound");
}

void check_item_responses(Fixture& original, Fixture& native) {
    unsigned sample = 0, declined = 0, points = 0, open_finishes = 0, reversed = 0;
    for (const u32 entry : {0x914666u, 0x914702u, 0x91479eu, 0x9147e8u, 0x91486au, 0x914906u})
        for (unsigned s = 0; s < HIT_SCENARIOS; ++s)
            for (const bool full : {false, true}) {
                const auto scenario = static_cast<HitScenario>(s);
                initialize_item_response(original, entry, sample, scenario, full);
                initialize_item_response(native, entry, sample, scenario, full);
                M68kState actual{};
                for (unsigned i = 0; i < 8; ++i) {
                    actual.d[i] = 0x351083ffu + 0x20003u * i + sample;
                    actual.a[i] = 0x82ae00u + 4u * i;
                }
                actual.pc = entry;
                actual.a[1] = primary;
                actual.a[4] = car;
                actual.a[7] = stack;
                actual.set_ccr(static_cast<u8>(sample & 31u));
                M68kState expect = actual;
                const bool open = scenario == WIN_OPEN;
                const bool expected_finish = run_original_item_response(original, expect, open);
                bool actual_finish = false;
                try {
                    const bool valid = xtr::primary_item_response(actual, native.memory, entry, [&](u32 function, u32 ret) {
                        native.runtime.push32(actual, ret);
                        actual.pc = function;
                        if (open && function == 0x9134a0) throw OpenArenaFinish{};
                        for (unsigned i = 0; i < 64 && actual.pc != ret; ++i) native.runtime.step_block(actual);
                        check(actual.pc == ret, "Native item response callback did not return");
                    });
                    if (!valid) {
                        std::fprintf(stderr, "Item response %06x scenario %u rejected full=%u\n", entry, s, full ? 1u : 0u);
                        throw std::runtime_error("Native item response rejected a valid fixture");
                    }
                } catch (const OpenArenaFinish&) {
                    actual_finish = true;
                }
                check(expected_finish == actual_finish, "Open arena finish handoff differed");
                const std::array regions{
                    std::pair{primary, transient_last + 2 - primary}, std::pair{car, 4u * 0xe2},
                    std::pair{seed, 4u}, std::pair{cue, 2u}, std::pair{notice_address, 12u},
                };
                for (const auto [base, bytes] : regions)
                    for (u32 i = 0; i < bytes; ++i) {
                        const auto a = native.ram.read8(base + i), e = original.ram.read8(base + i);
                        if (a == e) continue;
                        std::fprintf(stderr, "Item response %06x scenario %u at %06x has %02x, expected %02x\n",
                                     entry, s, base + i, a, e);
                        throw std::runtime_error("Item response RAM differs");
                    }
                for (unsigned i = 0; i < 8; ++i) {
                    if (expect.d[i] == actual.d[i] && expect.a[i] == actual.a[i]) continue;
                    std::fprintf(stderr, "Item response %06x scenario %u register %u D/A %08x/%08x, expected %08x/%08x\n",
                                 entry, s, i, actual.d[i], actual.a[i], expect.d[i], expect.a[i]);
                    throw std::runtime_error("Item response registers differ");
                }
                if (expect.pc != actual.pc || expect.ccr() != actual.ccr()) {
                    std::fprintf(stderr, "Item response %06x scenario %u PC/CCR %06x/%02x, expected %06x/%02x\n",
                                 entry, s, actual.pc, actual.ccr(), expect.pc, expect.ccr());
                    throw std::runtime_error("Item response continuation differs");
                }
                if (actual_finish)
                    check(original.ram.read32(expect.a[7]) == native.ram.read32(actual.a[7]),
                          "Arena finish return address differs");
                ++sample;
                declined += expect.pc == 0x914618;
                points += scenario == WARNING && original.ram.read8(notice_address + 1) == 0x38;
                open_finishes += expected_finish;
                reversed += scenario == WIN_LOCKED && entry != 0x91479e && original.ram.read16(car + 0xe2 + 0xe0) == 8;
            }
    check(declined && points && open_finishes && reversed, "Item response cases missed rejection or arena branches");
    std::printf("%u item response cases matched (%u declined, %u match-point cues, %u finish handoffs, %u rolled-back wins)\n",
                sample, declined, points, open_finishes, reversed);
}

enum class PickupCase {
    no_driver, held, active, globally_blocked, empty, first, append, full, max_full, immediate_respawn, sequence,
};

constexpr u32 pickup_entry = 0x916c24, pickup_end = 0x916e5e, pickup_restore = 0x919e76;
constexpr u32 pickup_grid = 0x68000, pickup_slots = 0x7b000, pickup_blank = 0x1234af38;
constexpr u32 pickup_journal = 0x8e1fdc, pickup_count = 0x8e1fda;

struct PickupFixture {
    u32 x, z, cell;
    u16 count, limit;
};

PickupFixture initialize_pickup(Fixture& fixture, PickupCase mode, unsigned sample) {
    using enum PickupCase;
    fixture.initialize(sample);
    auto& ram = fixture.ram;
    ram.write16(car + 2, mode == no_driver ? 0 : 0xfffe);
    ram.write16(car + 0x2c, mode == held ? 7 : mode == active ? 0xfffa : 0);
    ram.write16(0x90d72e, mode == globally_blocked ? 2 : 0);
    ram.write16(0x903b18, static_cast<u16>(11 + sample * 3));
    ram.write32(0x8e1fa6, pickup_grid);
    ram.write32(0x8e1fca, pickup_blank);
    if (sample % 8 == 0) std::fill_n(ram.host_ptr(deck), 39, 0);

    // Include rows from both sides of the original signed-word row wrap.
    const unsigned col = (sample * 71 + 29) & 511;
    const unsigned row = (sample * 53 + 8) & 511;
    const u32 x = (col << 23) + 3431 * sample;
    const u32 z = (row << 23) + 10789 * sample;
    const int signed_row = (row & 128u ? int(row & 255u) - 256 : int(row & 255u));
    const auto cell = pickup_grid + signed_row * 512 + col * 4;
    ram.write32(cell, mode == empty ? pickup_blank : 0x174671a4u + sample);
    ram.write32(cell + 4, 0x472a7389u + sample);
    const u16 tracked = mode == full ? 7 : mode == max_full ? 256 : mode == append ? 4 : 0;
    const u16 limit = mode == full ? 7 : mode == immediate_respawn ? 0 : mode == sequence ? 1 : 256;
    ram.write16(pickup_count, tracked);
    ram.write16(0x8e1fd2, limit);
    std::fill_n(ram.host_ptr(pickup_journal), 256 * 8, 0x62);
    for (unsigned i = 0; i < 256; ++i) {
        const auto tile = pickup_slots + i * 4;
        if (i < tracked) {
            ram.write32(pickup_journal + i * 8, tile);
            ram.write32(pickup_journal + i * 8 + 4, 0x170b1000u + i);
        }
        ram.write32(tile, pickup_blank);
    }
    return {x, z, cell, tracked, limit};
}

unsigned compare_surface_pickup(Fixture& original, Fixture& native, PickupFixture input, unsigned sample,
                                XtrPickupStep expected_step) {
    M68kState actual{};
    for (unsigned i = 0; i < 8; ++i) {
        actual.d[i] = 0x93768410 + sample + 0x20003u * i;
        actual.a[i] = 0x974208 + i * 8;
    }
    actual.d[0] = input.x;
    actual.d[1] = input.z;
    actual.a[2] = pickup_entry;
    actual.a[4] = car;
    actual.a[7] = stack;
    actual.pc = pickup_entry;
    actual.set_ccr(static_cast<u8>(sample & 31u));
    auto expect = actual;
    unsigned calls = 0;
    for (unsigned i = 0; i < 2048 && expect.pc != pickup_end; ++i) {
        calls += expect.pc == pickup_restore;
        original.runtime.step_block(expect);
    }
    XtrSurfacePickup pickup{};
    check(run_native_frame(actual, [&](auto* frame) { return xtr_drive_collect_pickup(frame, native.memory, &pickup); }),
          "Native rejected a valid pickup journal");
    check(expect.pc == pickup_end && actual.pc == expect.pc && expect.ccr() == actual.ccr(),
          "Surface pickup continuation or flags mismatch");
    if (pickup.step != expected_step || pickup.restored != (calls ? input.count : 0)) {
        std::fprintf(stderr, "Pickup sample %u step %d expected %d, restored %u expected %u\n",
                     sample, pickup.step, expected_step, pickup.restored, calls ? input.count : 0);
        throw std::runtime_error("Surface pickup did not exercise the intended step or respawn");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (actual.d[i] == expect.d[i] && actual.a[i] == expect.a[i]) continue;
        std::fprintf(stderr, "Pickup sample %u register %u D/A %08x/%08x, expected %08x/%08x\n",
                     sample, i, actual.d[i], actual.a[i], expect.d[i], expect.a[i]);
        throw std::runtime_error("Surface pickup registers differ");
    }
    for (const auto [address, size] : {std::pair{car, 0xe2u}, std::pair{input.cell, 4u}, std::pair{seed, 4u},
                                      std::pair{pickup_count, 2u + 256u * 8u}, std::pair{pickup_slots, 256u * 4u}}) {
        const auto a = native.ram.host_ptr(address), e = original.ram.host_ptr(address);
        const auto diff = std::mismatch(e, e + size, a);
        if (diff.first == e + size) continue;
        std::fprintf(stderr, "Pickup sample %u RAM differs at %06x (%02x versus %02x)\n",
                     sample, address + static_cast<u32>(diff.first - e), *diff.second, *diff.first);
        throw std::runtime_error("Surface pickup RAM differs");
    }
    return calls;
}

void check_surface_pickups(Fixture& original, Fixture& native) {
    using enum PickupCase;
    const std::array cases{no_driver, held, active, globally_blocked, empty, first, append, full, max_full, immediate_respawn};
    unsigned samples = 0, collects = 0, restores = 0, restored_tiles = 0;
    for (unsigned variant = 0; variant < 24; ++variant) {
        for (const auto mode : cases) {
            const auto input = initialize_pickup(original, mode, variant);
            initialize_pickup(native, mode, variant);
            const auto expected_step = mode < empty ? XTR_PICKUP_INELIGIBLE : mode == empty ? XTR_PICKUP_MISSING :
                                       XTR_PICKUP_COLLECTED;
            const unsigned restored = compare_surface_pickup(original, native, input, samples++, expected_step);
            check(restored == (expected_step == XTR_PICKUP_COLLECTED && input.count >= input.limit),
                  "Pickup journal did not reach the intended original restore arm");
            collects += expected_step == XTR_PICKUP_COLLECTED;
            restores += restored;
            restored_tiles += restored * input.count;
        }

        auto tile = initialize_pickup(original, sequence, variant);
        initialize_pickup(native, sequence, variant);
        check(compare_surface_pickup(original, native, tile, samples++, XTR_PICKUP_COLLECTED) == 0,
              "First pickup unexpectedly restored the journal");
        auto collect_next = [&](PickupFixture next, XtrPickupStep step, unsigned restoring) {
            original.ram.write16(car + 0x2c, 0);
            native.ram.write16(car + 0x2c, 0);
            const auto calls = compare_surface_pickup(original, native, next, samples++, step);
            check(calls == restoring, "Pickup sequence differed at the respawn boundary");
            check(original.ram.read32(tile.cell) == native.ram.read32(tile.cell), "Respawned tile differs after taking the next one");
            restores += calls;
            restored_tiles += calls * next.count;
            collects += step == XTR_PICKUP_COLLECTED;
        };
        ++collects;
        tile.count = 1;
        collect_next(tile, XTR_PICKUP_MISSING, 0);
        auto second = tile;
        second.cell += 4;
        second.x += 1u << 23;
        if ((tile.x >> 23) != 511) {
            collect_next(second, XTR_PICKUP_COLLECTED, 1);
            collect_next(tile, XTR_PICKUP_COLLECTED, 1);
        }
    }
    check(restores && restored_tiles && collects, "Pickup fixtures missed collection or respawn");
    std::printf("%u surface pickups matched (%u collected, %u journal restores, %u tiles restored)\n",
                samples, collects, restores, restored_tiles);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored Race.xtrp");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{file}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image), native(image);
        generated::install_blocks(original.runtime.blocks());
        generated::install_blocks(native.runtime.blocks()); // Only the original arena finish callback.
        check_selection(original, native);
        check_activation(original, native);
        check_homing_launch(original, native);
        check_planted_detonation(original, native);
        check_recovery_item_clear(original, native);
        check_primary_contact(original, native);
        check_item_responses(original, native);
        check_surface_pickups(original, native);
        return 0;
    } catch (const std::exception& problem) {
        std::fprintf(stderr, "%s\n", problem.what());
    } catch (const FatalError& problem) {
        std::fprintf(stderr, "%s at %06x\n", problem.reason, problem.address);
    } catch (const GuestFault& problem) {
        std::fprintf(stderr, "Guest fault %u at %06x\n", unsigned(problem.vector), problem.address);
    }
    return 1;
}
