#include "blocks.hpp"
#include "native_frame_oracle.hpp"
#include "race_driving.h"
#include "program_image.hpp"
#include "race_effects.h"
#include "race_projectile_abi.hpp"
#include "race_item_contact_abi.hpp"
#include "amiga_recomp/fragment_68020.hpp"
#include "amiga_recomp/runtime.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 slot = 0x90355a, active = slot - 2, dispatch = 0x918928;
constexpr u32 vectors = 0x8e2d7c, angles = 0x8e38bc, mode = 0x8e1540;
constexpr u32 routes = 0x8e1fbe, route_count = 0x8e1f9e, seed = 0x91cd88, global_cue = 0x9202b0;
constexpr u32 car = 0x13000, object = 0x13200, points = 0x13300, stack = 0x14000;
constexpr u32 step_end = 0x91891a, burst = 0x91844a, moving_impact = 0x918892;
constexpr u32 primary = 0x9032d4, primary_last = 0x9047e4, transient = 0x903b1e, transient_last = 0x9047e6;
constexpr u32 controllers = 0x904484, controller_last = 0x904482, launch_x = 0x917d82, decay_bank = 0x908000;
constexpr u32 trail = 0x15000, field_clock = 0x8e14b6, trail_height = 0x902356;
constexpr u32 prop = 0x16300, track_last = 0x9047e8, music_notice = 0x9217c9;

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
            check(first && ram.host_ptr(address + bytes - 1) == first + bytes - 1, "Noncontiguous oracle fixture");
            return first;
        },
        vectors, decay_bank, angles,
    };

    explicit Fixture(const xtr::ProgramImage& image) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        ram.write32(0x8e154a, decay_bank);
    }

    void original_pool_operation(u32 entry, M68kState& cpu) {
        const u32 end = entry == moving_impact ? step_end : 0x11200;
        if (entry != moving_impact) runtime.push32(cpu, end);
        cpu.pc = entry;
        for (unsigned i = 0; i < 2048; ++i) {
            if (cpu.pc == end) {
                check(cpu.a[7] == stack, "Original pool operation left the stack unbalanced");
                return;
            }
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original pool operation exceeded its instruction bound");
    }

    bool native_pool_operation(u32 entry, M68kState& cpu) {
        switch (entry) {
        case 0x914cfc: case 0x914dda: case 0x914eb0:
            return xtr::spawn_projectile_effect(cpu, memory, entry);
        case 0x917c66: case 0x917cf6:
            return xtr::launch_projectile_sprite(cpu, memory, entry == 0x917cf6);
        case 0x917d8e:
            return xtr::allocate_projectile(cpu, memory);
        case 0x918b6e:
            return xtr::mark_primary_sprite_boundary(cpu, memory);
        case 0x914f88:
            return run_native_frame(cpu, [&](auto* frame) { return xtr_drive_emit_trail(frame, memory); });
        case 0x91505e:
            return xtr::trigger_car_wreck(cpu, memory);
        case 0x9151f0:
            xtr::set_quiet_wreck_mode(cpu, memory);
            return true;
        case 0x915210:
            xtr::clear_car_collision_motion(cpu, memory);
            return true;
        case 0x914af6: case 0x914c04:
            return xtr::break_track_sprite(cpu, memory, entry == 0x914c04);
        case 0x91fd88:
            xtr::queue_race_notice(cpu, memory);
            return true;
        case moving_impact:
            return xtr::land_moving_projectile(cpu, memory);
        default:
            throw std::runtime_error("Unexpected pool operation");
        }
    }

    void initialize(u16 kind, u16 heading, u32 x, u32 z) {
        std::fill_n(ram.host_ptr(slot), XTR_PROJECTILE_BYTES, 0x5a);
        std::fill_n(ram.host_ptr(car), 0xc0, 0xa5);
        std::fill_n(ram.host_ptr(object), XTR_EFFECT_OBJECT_BYTES, 0x56);
        ram.write16(active, 4);
        ram.write8(global_cue, 0x57);
        ram.write32(seed, 0x4b62b32a);
        ram.write16(slot, kind);
        ram.write32(slot + 2, object);
        ram.write32(slot + 16, x);
        ram.write32(slot + 20, z);
        ram.write16(slot + 10, heading);
    }

    u32 original_step(u16 kind) {
        M68kState cpu{};
        cpu.pc = ram.read32(dispatch + 4 * kind);
        cpu.a[2] = slot;
        cpu.a[7] = stack;
        for (unsigned i = 0; i < 256; ++i) {
            if (cpu.pc == step_end || cpu.pc == burst || cpu.pc == moving_impact) {
                check(cpu.a[7] == stack, "Original step left the stack unbalanced");
                return cpu.pc;
            }
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original step exceeded its instruction bound");
    }

    u32 native_step(u16 kind) {
        u8* shot = ram.host_ptr(slot);
        switch (kind) {
        case 3:
            return xtr_tick_homing_projectile(memory, shot, ram.read16(mode)).on_course ? step_end : burst;
        case 12:
            xtr_roll_waypoint_cue(ram.host_ptr(seed), ram.host_ptr(global_cue));
            [[fallthrough]];
        case 2:
            xtr_tick_waypoint_projectile(memory, shot, ram.read32(routes), ram.read16(route_count));
            return step_end;
        case 4: case 13: case 15: {
            const bool moving = kind != 4;
            const auto arc = xtr_tick_ballistic_projectile(memory, shot, ram.host_ptr(active), moving);
            return moving && arc.landed ? moving_impact : step_end;
        }
        default:
            throw std::runtime_error("Unexpected test kind");
        }
    }
};

u32 compare(Fixture& original, Fixture& native, u16 kind, unsigned number) {
    const auto expected = original.original_step(kind), actual = native.native_step(kind);
    if (expected != actual) {
        std::fprintf(stderr, "Kind %u case %u reached %06x, expected %06x\n", kind, number, actual, expected);
        throw std::runtime_error("Projectile continuation differs");
    }
    const std::array regions{
        std::pair{active, 2u + XTR_PROJECTILE_BYTES}, std::pair{car, 0xc0u},
        std::pair{object, static_cast<u32>(XTR_EFFECT_OBJECT_BYTES)}, std::pair{seed, 4u},
        std::pair{global_cue, 1u},
    };
    for (const auto [address, bytes] : regions)
        for (u32 i = 0; i < bytes; ++i) {
            const auto a = native.ram.read8(address + i);
            const auto b = original.ram.read8(address + i);
            if (a != b) {
                std::fprintf(stderr, "Kind %u case %u at %06x has %02x, expected %02x\n", kind, number, address + i, a, b);
                throw std::runtime_error("Projectile state differs");
            }
        }
    return expected;
}

u32 make_pool_state(Fixture& fixture, unsigned primary_state, unsigned transient_state,
                    unsigned shots, unsigned sample, u32 entry) {
    auto& ram = fixture.ram;
    std::fill_n(ram.host_ptr(primary), transient_last + 2 - primary, 0x5a);
    std::fill_n(ram.host_ptr(car), 0xe2, 0xa5);
    ram.write32(car + 0x6c, sample % 2 ? 0x0061fedc : 0x34402870);
    ram.write32(car + 0x70, sample % 3 ? 0x00018052 : 0x43550000);
    write_ram16_68020(fixture.runtime, car + 0x5d, static_cast<u16>(4u * (sample * 139u % 720u) + 3u));
    ram.write16(car + 0x64, sample % 2 ? 0x8000 : 0);
    ram.write16(car + 0x7e, sample % 3 ? 0x26 : 0xff10);
    ram.write16(car + 0x78, sample % 2 ? 0x0045 : 0xff1b);
    ram.write16(car + 0x2c, primary_state == 3 ? 0xfffb : 17);
    ram.write16(car + 0x30, static_cast<u16>(sample % 5u));
    ram.write16(car + 2, static_cast<u16>(shots));
    ram.write16(0x90fb20, static_cast<u16>(transient_state != 0));
    ram.write8(global_cue, 0x57);
    ram.write32(launch_x, 0x401a0000);
    ram.write32(launch_x + 4, sample % 2 ? 0x00000000 : 0xc200800e);
    ram.write32(launch_x + 8, 0x3cae2100);

    for (unsigned i = 0; i <= XTR_PRIMARY_SPRITES; ++i)
        ram.write16(primary + 16 * i + 2, 0xffff);
    unsigned live = 0, hit = 0;
    for (unsigned i = 0; i < XTR_PRIMARY_SPRITES; ++i) {
        const bool used = primary_state == 3 || (primary_state == 2 && i < 5 && i != 2) ||
                          (primary_state == 1 && i == 0);
        if (used) {
            ++live;
            hit = i;
            ram.write16(primary + 16 * i + 2, static_cast<u16>(600 + 2 * i));
        } else if (primary_state == 2 && i == 2) {
            ram.write16(primary + 16 * i + 2, 0);
        }
    }
    ram.write16(primary_last, static_cast<u16>(live - 1u));
    if (primary_state == 0 && entry == 0x918b6e)
        ram.write16(primary + 2, 0); // Marker must be placed rather than found.

    const unsigned trans_count = transient_state == 2 ? XTR_TRANSIENT_SPRITES : transient_state ? 2 : 0;
    const unsigned ctrl_count = transient_state == 2 ? 17 : transient_state ? 2 : 0;
    ram.write16(transient_last, static_cast<u16>(trans_count - 1u));
    ram.write16(controller_last, static_cast<u16>(ctrl_count - 1u));
    for (unsigned i = 0; i < XTR_TRANSIENT_SPRITES; ++i)
        ram.write16(transient + 16 * i + 2, static_cast<u16>(i < trans_count ? 430 + i : 0xffffu));
    for (unsigned i = 0; i < XTR_TRANSIENT_SLOTS; ++i)
        ram.write32(controllers + XTR_TRANSIENT_BYTES * i + 2,
                    i < ctrl_count && (transient_state == 2 || i == 0) ? transient + 16 * i : 0);
    if (transient_state == 1)
        ram.write32(controllers + 2 * XTR_TRANSIENT_BYTES + 2, transient + 16); // Sparse controllers.

    for (unsigned i = 0; i < XTR_PROJECTILE_SLOTS; ++i)
        ram.write16(slot + i * XTR_PROJECTILE_BYTES, 0);
    if (shots) {
        ram.write16(slot, 7);
        ram.write16(slot + 2 * XTR_PROJECTILE_BYTES, 13);
    }
    ram.write16(active, shots ? 1 : 0xffff);
    ram.write32(slot + 2 * XTR_PROJECTILE_BYTES + 30, car);
    return primary + 16 * hit;
}

void compare_pool_state(Fixture& original, Fixture& native, u32 entry, unsigned sample,
                        const M68kState& expected, const M68kState& actual) {
    const std::array regions{
        std::pair{primary, track_last + 2 - primary}, std::pair{car, 0xe2u}, std::pair{launch_x, 12u},
        std::pair{global_cue, 1u}, std::pair{trail, static_cast<u32>(XTR_DUST_BANK_BYTES)},
        std::pair{object, static_cast<u32>(XTR_EFFECT_OBJECT_BYTES)}, std::pair{music_notice, 16u},
    };
    for (const auto [address, bytes] : regions)
        for (u32 i = 0; i < bytes; ++i)
            if (native.ram.read8(address + i) != original.ram.read8(address + i)) {
                std::fprintf(stderr, "Pool entry %06x case %u at %06x has %02x, expected %02x\n",
                             entry, sample, address + i, native.ram.read8(address + i), original.ram.read8(address + i));
                throw std::runtime_error("Effect pool bytes differ");
            }
    for (unsigned i = 0; i < 8; ++i) {
        if (actual.d[i] != expected.d[i] || actual.a[i] != expected.a[i]) {
            std::fprintf(stderr, "Pool entry %06x case %u register %u D/A %08x/%08x, expected %08x/%08x\n",
                         entry, sample, i, actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
            throw std::runtime_error("Effect pool calling convention differs");
        }
    }
    if (actual.ccr() != expected.ccr()) {
        std::fprintf(stderr, "Pool entry %06x case %u CCR %02x, expected %02x\n",
                     entry, sample, actual.ccr(), expected.ccr());
        throw std::runtime_error("Effect pool flags differ");
    }
}

void check_pool(Fixture& original, Fixture& native) {
    unsigned sample = 0, bursts = 0, exhausted = 0, resets = 0, landed = 0, wrecks = 0, protected_cars = 0, alt_art = 0;
    for (const u32 entry : {0x914cfcu, 0x914ddau, 0x914eb0u, 0x917c66u, 0x917cf6u, 0x917d8eu, 0x918b6eu,
                            moving_impact, 0x91505eu, 0x9151f0u, 0x915210u})
        for (unsigned primary_state = 0; primary_state < 4; ++primary_state)
            for (unsigned transient_state = 0; transient_state < 3; ++transient_state)
                for (unsigned shots = 0; shots < 2; ++shots) {
                    if (!primary_state && (entry == 0x914cfc || entry == 0x914dda || entry == moving_impact)) continue;
                    if (entry == moving_impact && !shots) continue;
                    M68kState expect{}, actual{};
                    for (unsigned i = 0; i < 8; ++i) {
                        expect.d[i] = actual.d[i] = 0x7210f000u + 0x10001u * i + sample;
                        expect.a[i] = actual.a[i] = 0x111100u + 4u * i;
                    }
                    expect.a[7] = actual.a[7] = stack;
                    expect.a[1] = make_pool_state(original, primary_state, transient_state, shots, sample, entry);
                    actual.a[1] = make_pool_state(native, primary_state, transient_state, shots, sample, entry);
                    expect.a[2] = actual.a[2] = slot + 2 * XTR_PROJECTILE_BYTES;
                    expect.a[4] = actual.a[4] = car;
                    expect.set_ccr(static_cast<u8>(sample & 31u));
                    actual.set_ccr(expect.ccr());
                    const auto old_sprite = expect.a[1];
                    original.original_pool_operation(entry, expect);
                    check(native.native_pool_operation(entry, actual), "Native pool operation rejected a valid fixture");
                    compare_pool_state(original, native, entry, sample++, expect, actual);
                    if (entry == 0x914cfc || entry == 0x914dda) {
                        check(!original.ram.read16(old_sprite + 2),
                             "Original burst did not release the primary sprite");
                        ++bursts;
                    }
                    exhausted += (entry == 0x917c66 || entry == 0x917cf6) && expect.n;
                    resets += (entry == 0x914cfc || entry == 0x914dda || entry == 0x914eb0) && transient_state == 2
                              && !original.ram.read16(transient_last) && !original.ram.read16(controller_last);
                    landed += entry == moving_impact && original.ram.read16(expect.a[3]) == 25;
                    if (entry == 0x91505e) {
                        check(original.ram.read8(global_cue) == 6, "Wreck cue was missing");
                        if (original.ram.read16(car + 4) == 19) {
                            ++wrecks;
                            alt_art += original.ram.read32(expect.a[5] + 8) == 0x906472;
                        } else {
                            ++protected_cars;
                        }
                    }
                }
    check(bursts && exhausted && resets && landed, "Pool cases missed burst, capacity, reset or parked replacement");
    std::printf("%u pool operations matched (%u bursts, %u full launches, %u resets, %u parked landings)\n",
                sample, bursts, exhausted, resets, landed);
    check(wrecks && protected_cars && alt_art && alt_art < wrecks, "Wreck cases missed protection or an art path");
    std::printf("%u wreck spawns (%u alternate art) and %u item-protected cars matched\n", wrecks, alt_art, protected_cars);
}

void check_trail(Fixture& original, Fixture& native) {
    const u32 entry = 0x914f88;
    unsigned sample = 0, positioned = 0, side_only = 0, full = 0;
    for (unsigned bank_state = 0; bank_state < 4; ++bank_state)
        for (unsigned phase = 0; phase < 8; ++phase)
            for (unsigned side = 0; side < 2; ++side) {
                for (auto* fixture : {&original, &native}) {
                    make_pool_state(*fixture, 0, 0, 0, sample, entry);
                    auto& ram = fixture->ram;
                    std::fill_n(ram.host_ptr(trail), XTR_DUST_BANK_BYTES, 0x96);
                    ram.write16(trail, bank_state == 3 ? 29 : bank_state == 2 ? 2 : 0xffff);
                    for (unsigned i = 0; i < 30; ++i)
                        ram.write16(trail + 4 + i * 16, bank_state == 3 ? 560 : 0xffff);
                    if (bank_state == 2) {
                        ram.write16(trail + 4, 0xfffd);
                        ram.write16(trail + 20, 0xfffe);
                        ram.write16(trail + 36, 750);
                        if (side) ram.write16(trail + 52, 0);
                    }
                    ram.write32(car + 0x16, bank_state ? trail : 0);
                    ram.write16(car + 0x0e, sample % 2 ? 0xffff : 0xfff6);
                    ram.write16(car + 0x1a, static_cast<u16>(side));
                    write_ram16_68020(fixture->runtime, car + 0x5d, phase ? 180u : 2860u);
                    ram.write32(field_clock, 0x12344560 + phase);
                    ram.write16(trail_height, 0x0190);
                }
                M68kState expect{}, actual{};
                for (unsigned i = 0; i < 8; ++i) {
                    expect.d[i] = actual.d[i] = 0x84017000u + 0x10001u * i + sample;
                    expect.a[i] = actual.a[i] = 0x181a00u + 4u * i;
                }
                expect.a[4] = actual.a[4] = car;
                expect.a[7] = actual.a[7] = stack;
                expect.set_ccr(static_cast<u8>(sample & 31u));
                actual.set_ccr(expect.ccr());
                original.original_pool_operation(entry, expect);
                check(native.native_pool_operation(entry, actual), "Native trail emission rejected a valid fixture");
                compare_pool_state(original, native, entry, sample++, expect, actual);
                if (phase == 0 || phase == 4) {
                    if (bank_state == 1 || bank_state == 2) {
                        positioned += original.ram.read16(expect.a[2] + 2) == 0xfffd;
                        side_only += original.ram.read16(expect.a[2] + 2) == 0xfffe;
                    }
                    full += bank_state == 3 && original.ram.read16(trail) == 29;
                }
            }
    check(positioned && side_only && full, "Trail cases missed a birth marker or full-bank refusal");
    std::printf("%u trail cases matched (%u positioned, %u side markers, %u full banks)\n",
                sample, positioned, side_only, full);
}

void check_surface_spray(Fixture& original, Fixture& native) {
    constexpr u32 entry = 0x9168ea, end = 0x916b24, material = 0x15980;
    struct SprayCase {
        u16 mode, item, state, kind;
        int speed, slip;
        u32 field;
        u16 clock;
        bool emits;
    };
    constexpr SprayCase cases[] = {
        {10, 0, 0, 0xfffc, 480, 0, 221, 1, true},
        {10, 0, 0, 0, 479, 0, 221, 0, false},
        {10, 0, 0, 0, -32768, 0, 221, 0, false},
        {0, 0xfffa, 21, 0xfffc, -480, 0, 223, 1, true},
        {0, 0xfffb, 22, 0xfffc, 650, 0, 223, 1, true},
        {0, 0xfffb, 21, 0xfffc, 650, 0, 223, 1, false},
        {0, 0xfffb, 21, 0xfffc, 650, 0, 223, 4, true},
        {0, 3, 0, 0xfffc, 479, 28, 222, 0, false},
        {0, 3, 0, 0xfffc, 480, 28, 222, 0, true},
        {0, 3, 0, 0xfffc, 480, 28, 223, 0, false},
        {0, 3, 0, 0xfffc, 480, 27, 221, 0, true},
        {0, 3, 0, 0xfffc, 480, 27, 221, 7, false},
        {0, 3, 0, 0xfffc, 480, -3, 228, 4, true},
        {0, 3, 0, 0xfffc, -1200, 27, 220, 7, true},
        {0, 3, 0, 0xfffc, -1200, 27, 0x80000002u, 7, true},
        {0, 0, 0, 0, 959, 28, 220, 0, false},
        {0, 0, 0, 0, 960, 27, 220, 0, true},
        {0, 0, 0, 0, 960, 27, 221, 0, false},
        {0, 0, 0, 0, -960, 28, 221, 0, true},
        {0, 0, 0, 0, 960, -3, 221, 0, false},
    };
    for (auto* fixture : {&original, &native})
        for (unsigned i = 0; i < 1100; ++i)
            fixture->ram.write16(vectors + i * 2, static_cast<u16>(i * 331u + 3383));
    unsigned sample = 0, placed = 0, full = 0, smoke = 0, raised = 0, wakes = 0, side_only = 0;
    for (const auto c : cases)
        for (unsigned bank_state = 0; bank_state < 4; ++bank_state)
            for (const unsigned side : {0u, 1u})
                for (const u16 heading : {64, 2600, 2860}) {
                    const u16 previous = bank_state == 3 ? 29 : bank_state == 2 ? 1 : 0xffff;
                    for (auto* fixture : {&original, &native}) {
                        auto& ram = fixture->ram;
                        std::fill_n(ram.host_ptr(trail), XTR_DUST_BANK_BYTES, 0x94);
                        std::fill_n(ram.host_ptr(car), 0xe2, 0xb2);
                        ram.write16(trail, previous);
                        for (unsigned i = 0; i < 30; ++i)
                            ram.write16(trail + 4 + i * 16, bank_state == 3 ? 561 : 0xffff);
                        if (bank_state == 2) {
                            ram.write16(trail + 4, 0xfffd);
                            ram.write16(trail + 20, 0xfffe);
                            if (side) ram.write16(trail + 36, 0);
                        }
                        ram.write16(car + 4, c.mode);
                        ram.write32(car + 0x16, bank_state ? trail : 0);
                        ram.write16(car + 0x1a, static_cast<u16>(side));
                        ram.write16(car + 0x20, c.state);
                        ram.write16(car + 0x2c, c.item);
                        ram.write16(car + 0x6a, static_cast<u16>(c.slip));
                        write_ram16_68020(fixture->runtime, car + 0x5d, heading);
                        ram.write16(material + 6, c.kind);
                        ram.write32(field_clock, c.field);
                        ram.write16(0x8e14c8, c.clock);
                        ram.write16(trail_height, 130 + sample % 337);
                    }
                    M68kState expect{};
                    for (unsigned i = 0; i < 8; ++i) {
                        expect.d[i] = 0x84017000u + 0x10001u * i + sample;
                        expect.a[i] = 0x181a00u + 4u * i;
                    }
                    expect.a[1] = material;
                    expect.a[4] = car;
                    expect.a[7] = stack;
                    expect.d[0] = 0xfc090fab + sample * 319u;
                    expect.d[1] = 0x0008bfed - sample * 457u;
                    expect.d[4] = (expect.d[4] & 0xffff0000u) | static_cast<u16>(c.speed);
                    expect.set_ccr(static_cast<u8>(sample & 31u));
                    expect.pc = entry;
                    auto actual = expect;
                    for (unsigned i = 0; i < 256 && expect.pc != end; ++i) original.runtime.step_block(expect);
                    check(expect.pc == end, "Original surface spray did not return to the ground effect");
                    check(run_native_frame(actual, [&](auto* frame) {
                              return xtr_drive_car_step(frame, native.memory);
                          }) == XTR_DRIVING_OK && actual.pc == end, "Native surface spray did not reach the ground effect");
                    compare_pool_state(original, native, entry, sample++, expect, actual);
                    const bool emitted = original.ram.read16(trail) == static_cast<u16>(previous + 1u);
                    check(emitted == (c.emits && bank_state && bank_state < 3), "Fixture missed its intended spray gate");
                    if (emitted) {
                        const auto kind = original.ram.read16(expect.a[2]);
                        wakes += kind == 0xfff6;
                        smoke += kind == 0xffff;
                        raised += kind == 0xfffc;
                        placed += original.ram.read16(expect.a[2] + 2) == 0xfffd;
                        side_only += original.ram.read16(expect.a[2] + 2) == 0xfffe;
                    }
                    full += c.emits && bank_state == 3;
                }
    check(placed && side_only && smoke && raised && wakes && full, "Surface spray cases missed an emission policy");
    std::printf("%u surface spray cases matched (%u placed, %u side markers, %u tyre smoke, %u raised, %u wakes, %u full banks)\n",
                sample, placed, side_only, smoke, raised, wakes, full);
}

void check_track_break(Fixture& original, Fixture& native) {
    unsigned sample = 0, capped_heights = 0, fallback_art = 0, resets = 0;
    for (const u32 entry : {0x914af6u, 0x914c04u})
        for (unsigned occupancy = 0; occupancy < 3; ++occupancy)
            for (const u16 height : {0, 130, 32767, 0x8000, 0xffeb})
                for (const bool has_broken : {false, true}) {
                    for (auto* fixture : {&original, &native}) {
                        make_pool_state(*fixture, 2, occupancy, 0, sample, entry);
                        auto& ram = fixture->ram;
                        std::fill_n(ram.host_ptr(object), XTR_EFFECT_OBJECT_BYTES, 0x37);
                        std::fill_n(ram.host_ptr(prop), 0x22, 0x46);
                        ram.write16(object, 0xfffc);
                        ram.write16(object + 2, 415);
                        ram.write16(object + 4, 610);
                        ram.write16(object + 6, 124);
                        ram.write16(prop, sample & 1u ? 0xeee1 : 0x810);
                        ram.write16(prop + 8, sample & 2u ? 0xf000 : 0x110);
                        ram.write16(prop + 0x10, height);
                        ram.write32(prop + 0x1a, 0x907000);
                        ram.write32(prop + 0x1e, has_broken ? 0x906600 : 0);
                        ram.write16(car + 0x5a, 550);
                        ram.write16(car + 0x64, sample % 2 ? 0xccd8 : 0x0454);
                        ram.write16(track_last, 2);
                    }
                    M68kState expect{}, actual{};
                    for (unsigned i = 0; i < 8; ++i) {
                        expect.d[i] = actual.d[i] = 0x519e1100u + 0x10001u * i + sample;
                        expect.a[i] = actual.a[i] = 0x931a00u + 4u * i;
                    }
                    expect.a[1] = actual.a[1] = object;
                    expect.a[2] = actual.a[2] = prop;
                    expect.a[4] = actual.a[4] = car;
                    expect.a[7] = actual.a[7] = stack;
                    expect.set_ccr(static_cast<u8>(sample & 31u));
                    actual.set_ccr(expect.ccr());
                    original.original_pool_operation(entry, expect);
                    check(native.native_pool_operation(entry, actual), "Native track debris rejected a valid fixture");
                    compare_pool_state(original, native, entry, sample++, expect, actual);
                    check(!original.ram.read16(object + 2) && original.ram.read16(track_last) == 1,
                          "Track debris did not release the track object");
                    capped_heights += ((height & 0x8000u) != 0);
                    fallback_art += entry == 0x914af6 && !has_broken;
                    resets += occupancy == 2 && !original.ram.read16(transient_last);
                }
    check(capped_heights && fallback_art && resets, "Track debris cases missed a height cap, fallback art or pool reset");
    std::printf("%u track debris cases matched (%u below floor, %u fallback art, %u pool resets)\n",
                sample, capped_heights, fallback_art, resets);
}

void check_race_notice(Fixture& original, Fixture& native) {
    constexpr u32 entry = 0x91fd88;
    unsigned sample = 0, queued = 0;
    for (const u8 enabled : {0, 1, 2, 3})
        for (const u32 value : {0u, 0x13500u, 0x80000000u})
            for (const u8 flags : {0, 15, 31}) {
                for (auto* fixture : {&original, &native}) {
                    auto& ram = fixture->ram;
                    ram.write8(0x920300, enabled);
                    ram.write8(global_cue + 1, 0x74);
                    ram.write32(0x9217de, value);
                    std::fill_n(ram.host_ptr(music_notice), 16, 0x26);
                }
                M68kState expect{}, actual{};
                expect.a[7] = actual.a[7] = stack;
                expect.set_ccr(flags);
                actual.set_ccr(flags);
                original.original_pool_operation(entry, expect);
                check(native.native_pool_operation(entry, actual), "Native tune notice rejected a valid fixture");
                compare_pool_state(original, native, entry, sample++, expect, actual);
                queued += original.ram.read8(music_notice + 1) == 0x74;
            }
    check(queued && queued < sample, "Race notice cases missed queued or suppressed notices");
    std::printf("%u race tune notice cases matched (%u queued)\n", sample, queued);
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
        constexpr std::array deltas{0, 1, -1, 129, -130, 130, 131, -220, 220, 221, 290, -291, -380, 381, 2100, -2100};
        constexpr std::array headings{0, 1, 176, 179, 180, 182, 359, 360, 540, 717, 719};
        unsigned homing = 0, escapes = 0, warnings = 0;
        for (const int dx : deltas)
            for (const int dz : deltas)
                for (const u16 heading : headings) {
                    const u32 x = homing % 2 ? 0x100 : 0x28408000, z = homing % 3 ? 0x35200000 : 0x60;
                    for (auto* fixture : {&original, &native}) {
                        fixture->initialize(3, heading, x, z);
                        auto& ram = fixture->ram;
                        ram.write32(slot + 12, car);
                        ram.write32(car + 0x6c, x + 0x20000u * static_cast<u32>(dx) + (homing % 2 ? 0 : 0x10000u));
                        ram.write32(car + 0x70, z + 0x20000u * static_cast<u32>(dz));
                        ram.write16(slot + 24, static_cast<u16>(homing % 22));
                        ram.write16(mode, homing % 5 < 2 ? 0xffff : 2);
                    }
                    escapes += compare(original, native, 3, homing++) == burst;
                    warnings += original.ram.read8(car + 0xb4) == 14;
                }
        check(escapes && warnings, "Homing cases missed the course edge or target cue");

        unsigned waypoint = 0, advanced = 0, wrapped = 0, cue = 0;
        constexpr std::array<u32, 7> distances{0, 1, 99, 100, 729, 8100, 0x7fffffff};
        for (const u16 kind : {2, 12})
            for (u16 index = 0; index < 3; ++index)
                for (const u32 closest : distances)
                    for (const u16 heading : headings) {
                        for (auto* fixture : {&original, &native}) {
                            fixture->initialize(kind, heading, waypoint % 2 ? 0x04320000 : 0x00020000, 0x04140000);
                            auto& ram = fixture->ram;
                            ram.write16(slot + 12, index);
                            ram.write32(slot + 24, closest);
                            ram.write32(routes, points);
                            ram.write16(route_count, 3);
                            ram.write32(points, 0x01f301f9);
                            ram.write32(points + 4, 0x020f0212);
                            ram.write32(points + 8, 0x024b0275);
                            if (waypoint % 2) ram.write32(seed, 0x80); // Produces the rare cue.
                        }
                        compare(original, native, kind, waypoint++);
                        const auto next = original.ram.read16(slot + 12);
                        advanced += next > index;
                        wrapped += !next && index != 0;
                        cue += original.ram.read8(global_cue) == 8;
                    }
        check(advanced && wrapped && cue, "Waypoint cases missed advance, wrap or global cue");

        unsigned arcs = 0, impacts = 0, retired = 0;
        for (const u16 kind : {4, 13, 15})
            for (const u16 heading : headings)
                for (const int speed : {-96, 0, 67, 200})
                    for (const int velocity : {-900, -1, 0, 100, 32767}) {
                        for (auto* fixture : {&original, &native}) {
                            fixture->initialize(kind, heading, arcs % 2 ? 0x2000 : 0x04120000, 0x04100000);
                            fixture->ram.write16(slot + 8, static_cast<u16>(speed));
                            fixture->ram.write16(slot + 12, static_cast<u16>(velocity));
                            fixture->ram.write16(slot + 24, arcs % 3 ? 520 : 0);
                        }
                        impacts += compare(original, native, kind, arcs++) == moving_impact;
                        retired += original.ram.read16(slot) == 0;
                    }
        check(impacts && retired, "Ballistic cases missed one of the two landing paths");
        std::printf("%u homing (%u bursts, %u warnings), %u waypoint (%u advances, %u wraps, %u cues), "
                    "%u ballistic (%u impact handoffs, %u retirements) matched\n",
                    homing, escapes, warnings, waypoint, advanced, wrapped, cue, arcs, impacts, retired);
        check_pool(original, native);
        check_trail(original, native);
        check_surface_spray(original, native);
        check_track_break(original, native);
        check_race_notice(original, native);
        return 0;
    } catch (const std::exception& problem) {
        std::fprintf(stderr, "%s\n", problem.what());
        return 1;
    } catch (const FatalError& problem) {
        std::fprintf(stderr, "%s at %06x\n", problem.reason, problem.address);
        return 1;
    } catch (const GuestFault& problem) {
        std::fprintf(stderr, "Guest fault %u at %06x\n", unsigned(problem.vector), problem.address);
        return 1;
    }
}
