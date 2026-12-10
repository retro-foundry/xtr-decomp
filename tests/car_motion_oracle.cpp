#include "blocks.hpp"
#include "native_frame_oracle.hpp"
#include "program_image.hpp"
#include "race_car_tick.h"
#include "race_driving.h"
#include "race_recovery_update.h"
#include "race_extra_view.h"
#include "race_vehicle_contact.h"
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
constexpr u32 car = 0x8e16da, stack = 0x15000, steering = 0x8e1508;
constexpr u32 frame_tick = 0x8e14b6, finish_request = 0x8e1506, coasting = 0x8e150c;
constexpr u32 driver_count = 0x8e1422, controls = 0x912c1e, other_notice = 0x90fa10;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrEffectMemory memory{
        &ram,
        [](void* opaque, u32 address, u32 bytes) {
            auto& ram = *static_cast<GuestMemory*>(opaque);
            auto* start = ram.host_ptr(address);
            check(start && ram.host_ptr(address + bytes - 1) == start + bytes - 1, "Noncontiguous car motion fixture");
            return start;
        },
        0x8e2d7c, 0x908000, 0x8e38bc,
    };

    explicit Fixture(const xtr::ProgramImage& image) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
    }

    M68kState initialize(u32 entry, unsigned sample) {
        std::fill_n(ram.host_ptr(car), 0xe2, static_cast<u8>(0x86u + sample));
        ram.write32(car + 0x6c, 0x32460000u + sample * 5238u);
        ram.write32(car + 0x70, 0x01feabf0u + sample * 14913u);
        ram.write16(car + 0x5a, static_cast<u16>(sample % 3 ? sample * 81 % 720 : 0));
        ram.write16(car + 0x64, sample % 2 ? 0x1032 : 0xfe02);
        ram.write16(steering, 0x6713);
        ram.write32(frame_tick, 0x1020300u + sample);
        ram.write16(finish_request, 0);
        ram.write32(coasting, 0x87acd35u);
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x781f5940u + 0x12047u * i + 221u * sample;
            cpu.a[i] = 0x456000 + i * 0x761;
        }
        cpu.a[4] = car;
        cpu.a[7] = stack;
        cpu.pc = entry;
        cpu.set_ccr(static_cast<u8>(sample));
        return cpu;
    }

    void run_to(M68kState& cpu, std::initializer_list<u32> exits) {
        for (unsigned i = 0; i < 1024; ++i) {
            if (i && std::find(exits.begin(), exits.end(), cpu.pc) != exits.end()) return;
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original car motion exceeded its instruction bound");
    }
};

void step_recovery(M68kState& state, XtrEffectMemory memory) {
    check(run_native_frame(state, [&](auto* frame) { return xtr_car_recovery_step(frame, memory); }),
          "Native recovery rejected an authored state");
}

void compare(Fixture& original, Fixture& native, const M68kState& expected,
             const M68kState& actual, u32 entry, unsigned sample) {
    if (expected.pc != actual.pc || expected.ccr() != actual.ccr()) {
        std::fprintf(stderr, "%06x sample %u PC/CCR %06x/%02x expected %06x/%02x\n", entry, sample,
                     actual.pc, actual.ccr(), expected.pc, expected.ccr());
        throw std::runtime_error("Car motion route or flags mismatch");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (expected.d[i] == actual.d[i] && expected.a[i] == actual.a[i]) continue;
        std::fprintf(stderr, "%06x sample %u register %u D/A %08x/%08x expected %08x/%08x\n", entry, sample, i,
                     actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
        throw std::runtime_error("Car motion scratch registers mismatch");
    }
    for (const auto [base, bytes] : {std::pair{car, 0xe2u}, std::pair{finish_request, 4u},
                                    std::pair{coasting, 4u}, std::pair{frame_tick, 4u}}) {
        for (unsigned i = 0; i < bytes; ++i) {
            const auto a = native.ram.read8(base + i), e = original.ram.read8(base + i);
            if (a == e) continue;
            std::fprintf(stderr, "%06x sample %u RAM %06x has %02x expected %02x\n", entry, sample, base + i, a, e);
            throw std::runtime_error("Car motion state differs");
        }
    }
}

void step_car(M68kState& state, XtrEffectMemory memory) {
    check(run_native_frame(state, [&](auto* frame) { return xtr_car_tick(frame, memory); }) == XTR_CAR_TICK_OK,
          "Native rejected an authored car state");
}

void check_dispatch(Fixture& original, Fixture& native) {
    constexpr u32 entry = XTR_DRIVE_MOTION;
    constexpr std::array<u32, 24> routes{0x916704, 0x916704, 0x916704, 0x916704, 0x916704,
        0x916704, 0x916704, 0x916704, 0x916704, 0x916704, 0x9166e8, 0x91666e, 0x916360,
        0, 0, 0, 0, 0, 0x916524, 0x9166f4, 0x916638, 0x9164a4, 0x9166b0, 0x9163d2};
    unsigned count = 0;
    for (unsigned mode = 0; mode < routes.size(); ++mode) {
        if (!routes[mode]) continue;
        for (const u16 correction : {0, 1, 3, 0x8000, 0xfffe, 0x7fff}) {
            auto expected = original.initialize(entry, count);
            auto actual = native.initialize(entry, count);
            expected.d[0] = actual.d[0] = (actual.d[0] & 0xffff0000u) | correction;
            original.ram.write16(car + 4, static_cast<u16>(mode));
            native.ram.write16(car + 4, static_cast<u16>(mode));
            original.run_to(expected, {routes[mode]});
            step_car(actual, native.memory);
            compare(original, native, expected, actual, entry, count++);
        }
    }
    std::printf("%u car motion dispatches matched (19 authored modes)\n", count);
}

void check_flight(Fixture& original, Fixture& native) {
    struct FlightCase { u16 height, velocity, phase; bool direct; u32 route; };
    constexpr u32 traction = XTR_DRIVE_SURFACE, airborne = XTR_VEHICLE_PROPOSE, landed = XTR_CAR_MODE_CLEAR;
    constexpr std::array cases{
        FlightCase{0, 0, 0, false, traction}, FlightCase{474, 37, 0, false, traction},
        FlightCase{475, 37, 0, false, airborne}, FlightCase{900, 18, 0, false, airborne},
        FlightCase{120, 0xfff0, 0, false, traction}, FlightCase{7, 0xfff9, 0, false, traction},
        FlightCase{7, 0xfff8, 0xffff, false, landed}, FlightCase{0, 0xffff, 0, false, landed},
        FlightCase{7, 0xfff7, 0, false, airborne}, FlightCase{0, 0xfe0b, 0, false, airborne},
        FlightCase{0, 0xfe0a, 0, false, airborne}, FlightCase{0, 0xfe09, 0, false, airborne},
        FlightCase{0, 0xf100, 0, false, airborne}, FlightCase{0x7fff, 1, 0xfffb, false, landed},
        FlightCase{0, 0xffff, 0, true, landed}, FlightCase{0, 0xff00, 0, true, airborne},
        FlightCase{100, 0x0000, 0, true, landed}, FlightCase{900, 0x8000, 0, true, airborne},
    };
    unsigned count = 0, rebounds = 0, traction_steps = 0, glides = 0, rests = 0;
    for (const auto c : cases)
        for (unsigned variation = 0; variation < 8; ++variation) {
            const u32 entry = c.direct ? XTR_CAR_LAND_BOUNCE : XTR_CAR_FLIGHT;
            auto expected = original.initialize(entry, count);
            auto actual = native.initialize(entry, count);
            for (auto* fixture : {&original, &native}) {
                fixture->ram.write16(car + 6, c.height);
                fixture->ram.write16(car + 8, c.velocity);
                fixture->ram.write16(car + 0xa, c.phase);
                fixture->ram.write8(car + 0xb4, static_cast<u8>(variation + 20));
            }
            original.run_to(expected, {traction, airborne, landed});
            step_car(actual, native.memory);
            check(expected.pc == c.route, "Flight fixture missed intended branch");
            compare(original, native, expected, actual, entry, count++);
            const bool bounced = expected.pc == airborne && original.ram.read8(car + 0xb4) == 5;
            rebounds += bounced;
            glides += expected.pc == airborne && !bounced;
            traction_steps += expected.pc == traction;
            rests += expected.pc == landed;
        }
    check(traction_steps && glides && rebounds && rests, "Flight fixtures omitted a motion path");
    std::printf("%u flight steps matched (%u traction, %u glides, %u bounces, %u landings)\n",
                count, traction_steps, glides, rebounds, rests);
}

void check_spin_and_contact(Fixture& original, Fixture& native) {
    unsigned spins = 0, ends = 0, routes = 0, quiet = 0;
    for (const u32 speed : {0u, 0x1ffu, 0x200u, 0x1a23u, 0xb3aa9u, 0x80000001u})
        for (const u32 heading : {0u, 0x150u, 0xb3ff8u, 0x7ffffffeu})
            for (const u16 reverse : {0, 0xffff}) {
                auto expected = original.initialize(XTR_CAR_SPIN_TICK, spins);
                auto actual = native.initialize(XTR_CAR_SPIN_TICK, spins);
                for (auto* fixture : {&original, &native}) {
                    fixture->ram.write32(car + 6, speed);
                    fixture->ram.write16(car + 0xa, reverse);
                    fixture->ram.write32(car + 0x5c, heading);
                }
                original.run_to(expected, {XTR_CAR_MODE_CLEAR, XTR_DRIVE_SURFACE});
                step_car(actual, native.memory);
                compare(original, native, expected, actual, XTR_CAR_SPIN_TICK, spins++);
                if (expected.pc == XTR_CAR_MODE_CLEAR) {
                    ++ends;
                    original.run_to(expected, {XTR_DRIVE_SURFACE});
                    step_car(actual, native.memory);
                    compare(original, native, expected, actual, XTR_CAR_MODE_CLEAR, spins);
                    check(native.ram.read16(car + 4) == 0, "Spin did not restore ground mode");
                }
            }
    for (const u16 window : {0, 1, 250, 0xffff})
        for (unsigned sample = 0; sample < 16; ++sample) {
            auto expected = original.initialize(XTR_VEHICLE_CONTACT, sample);
            auto actual = native.initialize(XTR_VEHICLE_CONTACT, sample);
            original.ram.write16(car + 0xcc, window);
            native.ram.write16(car + 0xcc, window);
            original.run_to(expected, {XTR_VEHICLE_ACCEPT, XTR_VEHICLE_SWEEP});
            auto frame = to_native_frame(actual);
            const XtrVehicleContact vehicle{native.memory, &frame, nullptr, nullptr};
            xtr_vehicle_contact_step(&vehicle);
            from_native_frame(actual, frame);
            if (actual.pc == XTR_VEHICLE_SWEEP) {
                check(original.ram.read32(expected.a[7]) == native.ram.read32(actual.a[7]), "Wall return differs");
            }
            compare(original, native, expected, actual, XTR_VEHICLE_CONTACT, routes++);
            quiet += actual.pc == XTR_VEHICLE_ACCEPT && native.ram.read16(car + 4) == 19;
        }
    check(ends && quiet == 16, "Motion fixtures missed a spin end or quiet return");
    std::printf("%u spins (%u exits) and %u collision handoffs (%u quiet recoveries) matched\n", spins, ends, routes, quiet);
}
void check_car_loop(Fixture& original, Fixture& native) {
    constexpr u32 stop = 0x16000;
    unsigned frames = 0, denied_frames = 0, inputs = 0, exit_edges = 0, forced = 0, laps = 0, capped = 0;
    for (const u16 locked : {0, 1, 2, 0xffff})
        for (const u16 drivers : {1, 3, 8})
            for (const u32 clock : {0u, 100u, 0x7fffffffu, 0xffffffffu}) {
                auto expected = original.initialize(XTR_CAR_FIELD_BEGIN, frames);
                auto actual = native.initialize(XTR_CAR_FIELD_BEGIN, frames);
                for (auto* fixture : {&original, &native}) {
                    fixture->ram.write16(finish_request, locked);
                    fixture->ram.write16(driver_count, drivers);
                    fixture->ram.write32(frame_tick, clock);
                }
                original.runtime.push32(expected, stop);
                native.runtime.push32(actual, stop);
                original.run_to(expected, {XTR_CAR_DRIVER_BEGIN, stop});
                step_car(actual, native.memory);
                check((expected.pc == stop) == (locked == 1), "Car frame fixture missed the exit gate");
                denied_frames += expected.pc == stop;
                compare(original, native, expected, actual, XTR_CAR_FIELD_BEGIN, frames++);
            }

    constexpr std::array<u32, 16> routes = {0x915646, 0x9152a4, 0x915304, 0x915304, 0x915362, 0x91548a,
        0x91554a, 0x91554a, 0x9153fa, 0x9154ea, 0x9155a8, 0x9155a8, 0x915646, 0x9152a4, 0x915304, 0x915304};
    for (const u16 mode : {0, 11, 12, 19})
        for (const u16 clearance : {0, 3, 4, 0xffff})
            for (const u16 finished : {0, 1, 0xffff})
                for (const u16 notice : {0, 0xffff})
                    for (unsigned mask = 0; mask < 32; ++mask) {
                        auto expected = original.initialize(XTR_CAR_DRIVER_BEGIN, inputs);
                        auto actual = native.initialize(XTR_CAR_DRIVER_BEGIN, inputs);
                        const auto index = (inputs / 3 + mask) % 8;
                        expected.d[7] = actual.d[7] = (actual.d[7] & 0xffff0000u) | index;
                        for (auto* fixture : {&original, &native}) {
                            fixture->ram.write16(car + 4, mode);
                            fixture->ram.write16(car + 0x78, clearance);
                            fixture->ram.write16(car + 0xb2, finished);
                            fixture->ram.write16(other_notice, notice);
                            std::fill_n(fixture->ram.host_ptr(controls), 8, 0xc7);
                            fixture->ram.write8(controls + index, static_cast<u8>(0xa0u | mask));
                        }
                        const bool must_force = mode > 12 || (mode == 12 && clearance != 0xffff && clearance > 3);
                        const auto next = must_force ? 0x916246 : routes[finished == 0xffff ? 0 : mask & 15u];
                        original.run_to(expected, {next});
                        step_car(actual, native.memory);
                        compare(original, native, expected, actual, XTR_CAR_DRIVER_BEGIN, inputs++);
                        check(original.ram.read32(expected.a[7]) == native.ram.read32(actual.a[7]), "Driver counter stack differs");
                        const bool requested = original.ram.read16(finish_request) == 1;
                        check(requested == (finished == 0xffff && notice == 0xffff && (mask & 0x10u)),
                              "Car input fixture missed the finish edge");
                        exit_edges += requested;
                        forced += must_force;
                    }

    for (const u16 remaining : {0, 1, 7})
        for (const u16 lap : {0, 1, 0xffff})
            for (const u16 finished : {0, 1, 0xffff})
                for (const u16 clock : {0, 0x7ffd, 0x7ffe, 0x7fff, 0xfffb, 0xfffe, 0xffff}) {
                    auto expected = original.initialize(XTR_CAR_DRIVER_END, laps);
                    auto actual = native.initialize(XTR_CAR_DRIVER_END, laps);
                    const u32 saved = 0x536f0000u | remaining;
                    for (auto* fixture : {&original, &native}) {
                        fixture->ram.write16(car + 0xa2, lap);
                        fixture->ram.write16(car + 0xb2, finished);
                        fixture->ram.write16(car + 0x9a, clock);
                    }
                    original.runtime.push32(expected, saved);
                    native.runtime.push32(actual, saved);
                    original.run_to(expected, {XTR_CAR_DRIVER_BEGIN, XTR_CAR_FIELD_END});
                    step_car(actual, native.memory);
                    compare(original, native, expected, actual, XTR_CAR_DRIVER_END, laps++);
                    capped += original.ram.read16(car + 0x9a) == 0xfffc;
                }
    check(denied_frames && exit_edges && forced && capped, "Car loop fixtures missed an exit, forced input or elapsed-clock clamp");
    std::printf("%u car frame starts (%u finished), %u input steps (%u finish requests, %u forced), "
                "%u lap clocks (%u capped) matched\n", frames, denied_frames, inputs, exit_edges, forced, laps, capped);
}

constexpr u32 recover_modes = 0x8e1540, gate_list = 0x18300, recovery_points = 0x18400, arena_points = 0x18500;
constexpr u32 recover_seed = 0x91cd88, recover_dust = 0x19000;

void initialize_recovery(Fixture& fixture, unsigned sample) {
    auto& ram = fixture.ram;
    std::fill_n(ram.host_ptr(car + 0xe2), 2 * 0xe2, 0x43);
    std::fill_n(ram.host_ptr(0x9032d4), 0x9047ea - 0x9032d4, 0);
    std::fill_n(ram.host_ptr(recover_dust), XTR_DUST_BANK_BYTES, 0x55);
    ram.write16(recover_dust, 0xffff);
    ram.write16(0x9047e6, 0xffff);
    ram.write16(0x904482, 0xffff);
    ram.write16(0x903558, 0xffff);
    ram.write16(driver_count, 3);
    ram.write32(recover_seed, sample ? 0x13578da0u + 89123u * sample : 0);
    ram.write32(0x8e1fa2, arena_points);
    ram.write32(0x8e1fb6, gate_list);
    ram.write32(0x8e1fba, recovery_points);
    ram.write32(0x917d82, 0x15523a10u + sample);
    ram.write32(0x917d86, 0x67864210u - sample);
    ram.write16(0x902356, 100);
    ram.write32(car + 0x16, recover_dust);
    ram.write16(car + 0x1a, sample & 1u);
    ram.write16(car + 0xae, static_cast<u16>(sample % 7));
    write_ram16_68020(fixture.runtime, car + 0x5d, static_cast<u16>((300 + 199 * sample) % 2880));
    for (unsigned i = 0; i < 7; ++i) {
        const auto heading = static_cast<u16>((135 + i * 81) % 720);
        ram.write16(gate_list + 16 * i + 4, heading);
        ram.write16(recovery_points + 4 * i, static_cast<u16>(400 + 12 * i));
        ram.write16(recovery_points + 4 * i + 2, static_cast<u16>(560 - 13 * i));
        ram.write32(arena_points + 4 + i * 4, 0x0089ac29u + 99231u * i);
        ram.write32(arena_points + 0x24 + i * 4, 0x012ebaf1u - 55876u * i);
        ram.write16(arena_points + 0x44 + i * 2, heading);
    }
}

void compare_recovery(Fixture& original, Fixture& native, const M68kState& expected,
                      const M68kState& actual, u32 entry, unsigned sample) {
    compare(original, native, expected, actual, entry, sample);
    for (const auto [base, bytes] : {std::pair{car + 0xe2, 2u * 0xe2}, std::pair{recover_seed, 4u},
                                    std::pair{0x9032d4u, 0x9047eau - 0x9032d4u},
                                    std::pair{recover_dust, u32(XTR_DUST_BANK_BYTES)}}) {
        const auto a = native.ram.host_ptr(base), e = original.ram.host_ptr(base);
        const auto diff = std::mismatch(e, e + bytes, a);
        if (diff.first == e + bytes) continue;
        const auto address = base + static_cast<u32>(diff.first - e);
        std::fprintf(stderr, "%06x recovery sample %u pool RAM %06x has %02x expected %02x\n",
                     entry, sample, address, *diff.second, *diff.first);
        throw std::runtime_error("Car recovery pool or peer state differs");
    }
}

void check_return_drive(Fixture& original, Fixture& native) {
    for (auto* fixture : {&original, &native})
        for (unsigned i = 0; i < 1100; ++i)
            fixture->ram.write16(0x8e2d7c + 2 * i, static_cast<u16>(i * 331u + 17991u));
    unsigned transfer = 0, arrivals = 0, arenas = 0;
    for (const bool arena : {false, true})
        for (unsigned variant = 0; variant < 12; ++variant) {
            auto expected = original.initialize(XTR_RECOVERY_BEGIN, variant);
            auto actual = native.initialize(XTR_RECOVERY_BEGIN, variant);
            for (auto* fixture : {&original, &native}) {
                initialize_recovery(*fixture, variant);
                fixture->ram.write16(recover_modes, arena ? 0x8000 : 0);
                fixture->ram.write16(car + 0x2c, variant & 1u ? 0xfffa : 0);
                fixture->ram.write16(car + 0x30, 2);
            }
            original.run_to(expected, {XTR_RECOVERY_DRIVER_TAIL, XTR_RECOVERY_DROP});
            step_recovery(actual, native.memory);
            compare_recovery(original, native, expected, actual, XTR_RECOVERY_BEGIN, transfer++);
            arenas += arena;
            for (unsigned tick = 2; tick <= 75; ++tick) {
                expected.pc = actual.pc = XTR_RECOVERY_TRAVEL;
                original.ram.write32(frame_tick, 2000 + tick);
                native.ram.write32(frame_tick, 2000 + tick);
                original.run_to(expected, {XTR_RECOVERY_DRIVER_TAIL, XTR_RECOVERY_DROP});
                step_recovery(actual, native.memory);
                compare_recovery(original, native, expected, actual, XTR_RECOVERY_TRAVEL, transfer++);
                check((expected.pc == XTR_RECOVERY_DROP) == (tick == 75), "Car transfer did not reach the exact arrival field");
                arrivals += expected.pc == XTR_RECOVERY_DROP;
            }
        }
    std::printf("%u track-return travel steps matched (%u complete transfers, %u arena starts)\n", transfer, arrivals, arenas);
}

void check_recovery_holds(Fixture& original, Fixture& native) {
    constexpr auto tail = XTR_RECOVERY_DRIVER_TAIL, depart = XTR_RECOVERY_BEGIN;
    struct HoldCase { u32 entry; u16 height, velocity, phase, rise; u32 end; };
    const std::array cases{
        HoldCase{XTR_RECOVERY_DELAY_PHASE, 1, 0, 0, 0, tail}, HoldCase{XTR_RECOVERY_DELAY_PHASE, 0, 0, 0, 0, depart},
        HoldCase{XTR_RECOVERY_WAIT_PHASE, 1, 1, 1, 0, tail}, HoldCase{XTR_RECOVERY_WAIT_PHASE, 0, 0, 0, 0, tail},
        HoldCase{XTR_RECOVERY_WAIT_PHASE, 1, 0, 0, 0, tail}, HoldCase{XTR_RECOVERY_WAIT_PHASE, 1, 0, 1, 0, depart},
        HoldCase{XTR_RECOVERY_LIFT, 0, 0, 0, 689, tail}, HoldCase{XTR_RECOVERY_LIFT, 0, 0, 0, 690, depart},
        HoldCase{XTR_RECOVERY_LIFT, 0, 0, 0, 0xfffc, tail},
        HoldCase{XTR_RECOVERY_HAZARD, 0xffed, 0, 0, 0, tail}, HoldCase{XTR_RECOVERY_HAZARD, 0xffee, 0, 0, 0, tail},
        HoldCase{XTR_RECOVERY_HAZARD, 0xffd9, 0, 0, 0, tail}, HoldCase{XTR_RECOVERY_HAZARD, 0xff9e, 0, 0, 0, tail},
        HoldCase{XTR_RECOVERY_HAZARD, 0xff9d, 0, 0, 0, depart},
    };
    unsigned steps = 0, starts = 0;
    for (const auto c : cases)
        for (unsigned sample = 0; sample < 8; ++sample) {
            auto expected = original.initialize(c.entry, steps);
            auto actual = native.initialize(c.entry, steps);
            for (auto* fixture : {&original, &native}) {
                initialize_recovery(*fixture, sample);
                fixture->ram.write16(car + 6, c.height);
                fixture->ram.write16(car + 8, c.velocity);
                fixture->ram.write16(car + 0xa, c.phase);
                fixture->ram.write16(car + 0x1c, c.rise);
                fixture->ram.write16(car + 0xe, 0xfffd);
                if (c.entry == XTR_RECOVERY_HAZARD) fixture->ram.write32(car + 8, 0x9092d2);
                fixture->ram.write32(frame_tick, 0x100 + sample);
            }
            original.run_to(expected, {tail, depart});
            step_recovery(actual, native.memory);
            check(expected.pc == c.end, "Recovery hold fixture did not reach its expected continuation");
            compare_recovery(original, native, expected, actual, c.entry, steps++);
            starts += expected.pc == depart;
        }
    std::printf("%u recovery hold and hazard ticks matched (%u began return)\n", steps, starts);
}

void check_recovery_drop(Fixture& original, Fixture& native) {
    constexpr u32 tail = XTR_RECOVERY_DRIVER_TAIL, landing = XTR_CAR_LAND_BOUNCE;
    struct DropCase { u16 height, velocity; bool human, peer; u32 end; };
    const std::array cases{
        DropCase{0x1903, 0, false, false, tail}, DropCase{0x1901, 0xfff1, true, true, tail},
        DropCase{0x1900, 0, false, false, tail}, DropCase{0x1900, 0, true, false, tail},
        DropCase{0x1900, 0, true, true, tail}, DropCase{0x1800, 0x500, false, false, tail},
        DropCase{0x1800, 0xfe00, false, false, tail}, DropCase{5, 0xfff6, false, false, landing},
        DropCase{0, 0xfffe, true, true, landing}, DropCase{0, 0xfffe, false, true, landing},
        DropCase{0x1900, 0x8000, true, false, landing},
    };
    unsigned steps = 0, landings = 0, shield = 0, held = 0, staggered = 0;
    for (const auto c : cases)
        for (unsigned sample = 0; sample < 12; ++sample) {
            auto expected = original.initialize(XTR_RECOVERY_DROP, steps);
            auto actual = native.initialize(XTR_RECOVERY_DROP, steps);
            expected.a[5] = actual.a[5] = 0x18780;
            const unsigned selected = sample & 1u ? 1 : 2;
            for (auto* fixture : {&original, &native}) {
                initialize_recovery(*fixture, sample);
                auto& ram = fixture->ram;
                ram.write32(frame_tick, 2550);
                ram.write16(car + 2, c.human ? 1 : 0);
                ram.write16(car + 6, c.height);
                ram.write16(car + 8, c.velocity);
                for (unsigned j = 1; j < 3; ++j) {
                    const auto other = car + 0xe2 * j;
                    ram.write16(other + 4, c.peer ? 18 : 21);
                    ram.write16(other + 6, 0x1301);
                    ram.write32(other + 0xa, j == selected ? 2501 + sample * 19 : 1007);
                    ram.write16(other + 0xae, ram.read16(car + 0xae));
                }
            }
            original.run_to(expected, {tail, landing});
            step_recovery(actual, native.memory);
            check(expected.pc == c.end, "Descent fixture did not reach its expected continuation");
            compare_recovery(original, native, expected, actual, XTR_RECOVERY_DROP, steps++);
            landings += expected.pc == landing;
            shield += original.ram.read16(0x90355a + 0x1c) == 200;
            held += expected.pc == tail && c.height == 0x1900 && original.ram.read16(car + 6) == 0x1900;
            staggered += original.ram.read16(car + 0xe2 * selected + 6) == 0x1356;
        }
    check(landings && shield && held && staggered, "Descent fixtures omitted landing, shield, wait, or staggering");
    std::printf("%u return descent steps matched (%u landings, %u shields, %u waits, %u staggered cars)\n",
                steps, landings, shield, held, staggered);
}

constexpr u32 notice_slots = 0x90f9a8, reserved_view = 0x90fa08, notice_gates = 0x1ac00;
constexpr u32 local_split = 0x8e1416, local_first = 0x8e1418;

unsigned run_original_wrong_way(Fixture& fixture, M68kState& cpu) {
    unsigned calls = 0;
    for (unsigned i = 0; i < 512; ++i) {
        if (cpu.pc == XTR_CAR_DRIVER_END) return calls;
        if (cpu.pc == 0x91ca64 || cpu.pc == 0x91cad0) {
            // Compare the original warning logic through the existing SDL
            // record seam. Legacy sprite-strip draws are not part of SDL.
            const auto player = static_cast<u16>(cpu.d[7]);
            check(player < 8, "Original wrong-way selected invalid local view");
            const u32 slot = notice_slots + 8u * player;
            if (cpu.pc == 0x91ca64) {
                arecomp::sem::logic_flags16(cpu, cpu.d[4]);
                for (unsigned reg = 4; reg <= 7; ++reg)
                    fixture.ram.write16(slot + 2u * (reg - 4), static_cast<u16>(cpu.d[reg]));
                calls += 1;
            } else {
                const auto before = fixture.ram.read16(slot);
                arecomp::sem::logic_flags16(cpu, before);
                if (!(before & 0x8000u)) fixture.ram.write16(slot, 0xffff);
                calls += 2;
            }
            cpu.pc = fixture.runtime.pop32(cpu);
        } else {
            fixture.runtime.step_block(cpu);
        }
    }
    throw std::runtime_error("Original wrong-way step exceeded its instruction bound");
}

unsigned check_wrong_way_step(Fixture& original, Fixture& native, M68kState expected, M68kState actual, unsigned sample) {
    const auto action = run_original_wrong_way(original, expected);
    step_car(actual, native.memory);
    compare(original, native, expected, actual, XTR_CAR_WRONG_WAY, sample);
    check(std::equal(original.ram.host_ptr(notice_slots), original.ram.host_ptr(notice_slots) + 64,
                     native.ram.host_ptr(notice_slots)), "Wrong-way display record differs");
    return action;
}

void initialize_wrong_way(Fixture& fixture, bool split, bool opposite, u16 gap, u8 phase, u16 clock,
                          u16 visible, unsigned guard, unsigned sample) {
    auto& ram = fixture.ram;
    ram.write16(car + 0x1a, guard == 1 ? 0 : 0xffff);
    ram.write16(car + 0xb2, guard == 2 ? 1 : 0);
    ram.write16(recover_modes, guard == 3 ? 0x8000 : 1);
    ram.write32(frame_tick, guard == 4 ? 199 : guard == 5 ? 0xffffffffu : 200u);
    ram.write16(car + 0x32, split ? 4 : 1);
    ram.write16(local_split, split ? 1 : 0);
    ram.write16(local_first, split ? 3 : 0);
    ram.write32(0x8e1fb6, notice_gates);
    ram.write16(0x8e1f9e, 5);
    ram.write16(car + 0xae, opposite ? 0 : 2);
    const unsigned heading = opposite ? 50 : 650;
    write_ram16_68020(fixture.runtime, car + 0x5d, static_cast<u16>(4 * heading + sample % 4));
    ram.write16(notice_gates + 4 + (opposite ? 4 : 1) * 16, static_cast<u16>(opposite ? heading + gap : heading - gap));
    ram.write8(car + 0xb6, phase);
    ram.write16(car + 0xb8, clock);
    std::fill_n(ram.host_ptr(notice_slots), 64, 0x5a);
    ram.write16(notice_slots + 8, visible);
    ram.write16(reserved_view, guard == 6 ? 1 : 0);
    ram.write16(reserved_view + 2, guard == 6 ? 70 : 0);
}

void check_wrong_way(Fixture& original, Fixture& native) {
    unsigned cases = 0, shows = 0, hides = 0;
    for (const u16 gap : {0, 199, 200, 520, 521})
        for (const bool split_and_wrap : {false, true})
            for (const u8 phase : {0, 1, 0xff})
                for (const u16 clock : {0, 1, 2, 0xffff, 0x8000})
                    for (const u16 visible : {0xffff, 10, 6})
                        for (unsigned guard = 0; guard < 7; ++guard) {
                            auto expected = original.initialize(XTR_CAR_WRONG_WAY, cases);
                            auto actual = native.initialize(XTR_CAR_WRONG_WAY, cases);
                            for (auto* fixture : {&original, &native})
                                initialize_wrong_way(*fixture, split_and_wrap, split_and_wrap, gap, phase, clock,
                                                     visible, guard, cases);
                            const auto action = check_wrong_way_step(original, native, expected, actual, cases++);
                            shows += action == 1;
                            hides += action == 2;
                            if (guard && guard < 6) check(!action, "Gated fixture posted a wrong-way warning");
                        }

    auto expected = original.initialize(XTR_CAR_WRONG_WAY, 0);
    auto actual = native.initialize(XTR_CAR_WRONG_WAY, 0);
    for (auto* fixture : {&original, &native}) initialize_wrong_way(*fixture, false, false, 201, 0, 0, 0xffff, 0, 0);
    for (unsigned field = 200; field <= 277; ++field) {
        for (auto* fixture : {&original, &native}) {
            auto& ram = fixture->ram;
            ram.write32(frame_tick, field);
            if (field == 250) ram.write16(notice_slots + 8, 6);
            if (field == 251) ram.write16(notice_slots + 8, 0xffff);
            if (field == 252) write_ram16_68020(fixture->runtime, car + 0x5d, 448 * 4);
        }
        const auto action = check_wrong_way_step(original, native, expected, actual, cases++);
        check(action == (field == 251 ? 1u : field == 277 ? 2u : 0u), "Wrong-way delay, retry or hide field changed");
        shows += action == 1;
        hides += action == 2;
    }
    check(shows && hides, "Wrong-way fixtures missed a show or hide");
    std::printf("%u wrong-way steps matched (%u shown, %u hidden)\n", cases, shows, hides);
}

constexpr u32 fixed_points = 0x1b800, extra_count = 0x8e1fd8, extra_refresh = 0x8e1544;

void compare_view(Fixture& original, Fixture& native, const M68kState& expected, const M68kState& actual,
                  u32 entry, unsigned sample) {
    compare(original, native, expected, actual, entry, sample);
    for (const auto [base, bytes] : {std::pair{u32(XTR_EXTRA_VIEW_RECORD), 0xe2u}, std::pair{u32(XTR_EXTRA_VIEW_CONFIG), 14u},
                                    std::pair{extra_refresh, 2u}, std::pair{fixed_points, 32u}}) {
        const auto src = original.ram.host_ptr(base), dst = native.ram.host_ptr(base);
        const auto diff = std::mismatch(src, src + bytes, dst);
        if (diff.first == src + bytes) continue;
        std::fprintf(stderr, "Extra view %06x sample %u RAM %06x has %02x expected %02x\n", entry, sample,
                     base + static_cast<u32>(diff.first - src), *diff.second, *diff.first);
        throw std::runtime_error("Extra-view record differs");
    }
}

void initialize_extra(Fixture& fixture, unsigned sample, u16 mode, u16 timer, unsigned variant) {
    auto& ram = fixture.ram;
    const auto source = sample & 1u ? car : car + 2 * 0xe2;
    if (source != car) std::fill_n(ram.host_ptr(source), 0xe2, 0xc4);
    std::fill_n(ram.host_ptr(XTR_EXTRA_VIEW_RECORD), 0xe2, static_cast<u8>(sample + 27));
    const u16 x = variant == 3 ? 0x7ff0 : 420;
    const u16 z = variant == 3 ? 0x0020 : 655;
    ram.write32(source + 0x6c, (u32(x) << 17) + (sample * 6583u & 0x1ffffu));
    ram.write32(source + 0x70, (u32(z) << 17) + (sample * 8571u & 0x1ffffu));
    ram.write16(source + 0xa2, static_cast<u16>(1 + sample % 11));
    ram.write16(source + 0xaa, static_cast<u16>(8 - sample % 8));
    ram.write16(source + 0x52, sample & 1u ? 0x791 : 0xf9aa);
    ram.write16(source + 0x86, static_cast<u16>(sample + 81));
    ram.write16(source + 0x88, sample & 1u ? 628 : 0xff90);
    ram.write16(source + 0x8a, static_cast<u16>(sample * 391 % 720));
    ram.write32(source + 0x56, sample & 1u ? 0x7ff61921 : 0x9a631d10);
    ram.write32(source + 0x5c, 0x7a1f84u - sample * 631u);
    ram.write16(XTR_EXTRA_VIEW_CONFIG, 1);
    write_ram32_68020(fixture.runtime, XTR_EXTRA_VIEW_CONFIG + 2, source);
    ram.write16(XTR_EXTRA_VIEW_CONFIG + 6, mode);
    ram.write16(XTR_EXTRA_VIEW_CONFIG + 8, static_cast<u16>(sample + 236));
    ram.write16(XTR_EXTRA_VIEW_CONFIG + 10, sample & 1u ? 30 : 0xfff0);
    ram.write16(XTR_EXTRA_VIEW_CONFIG + 12, sample % 3 == 0 ? 0xfffe : sample % 3 == 1 ? 360 : 0);
    ram.write32(0x8e1fd4, fixed_points);
    ram.write16(extra_count, 6);
    ram.write16(extra_refresh, timer);
    const std::array dx{0, 36, -14, 81, -23, 75};
    const std::array dz{0, -18, -13, 0, 4, -80};
    std::fill_n(ram.host_ptr(fixed_points), 32, 0x97);
    for (unsigned i = 0; i < 6; ++i) {
        const int offset_x = variant == 0 ? 0 : variant == 2 ? dx[i] : dx[i] - 7;
        const int offset_z = variant == 0 ? 0 : variant == 1 ? 0 : dz[i] + 3;
        const unsigned p = (i + sample) % 6;
        ram.write16(fixed_points + p * 4, static_cast<u16>(x + offset_x));
        ram.write16(fixed_points + p * 4 + 2, static_cast<u16>(z + offset_z));
    }
}

void check_extra_view(Fixture& original, Fixture& native) {
    constexpr u32 done = 0x17f80;
    unsigned calls = 0, following = 0, complete = 0, neighbors = 0, axis = 0, diagonal = 0, frames = 0;
    for (const u16 mode : {0xffff, 0x81fa, 0, 2, 5, 255})
        for (const u16 clock : {0, 1, 3, 0xffff})
            for (unsigned variant = 0; variant < 4; ++variant)
                for (unsigned sample = 0; sample < 4; ++sample) {
                    auto expected = original.initialize(XTR_CAR_VIEW_TICK, calls);
                    auto actual = native.initialize(XTR_CAR_VIEW_TICK, calls);
                    initialize_extra(original, sample, mode, clock, variant);
                    initialize_extra(native, sample, mode, clock, variant);
                    original.runtime.push32(expected, done);
                    native.runtime.push32(actual, done);
                    original.run_to(expected, {done});
                    step_car(actual, native.memory);
                    compare_view(original, native, expected, actual, XTR_CAR_VIEW_TICK, calls++);
                    if (mode & 0x8000u) {
                        ++following;
                    } else {
                        const bool full = mode == 255 || clock == 0xffff || clock == 0;
                        complete += full;
                        neighbors += !full;
                        axis += expected.a[0] == native.memory.vectors;
                        diagonal += expected.a[0] != native.memory.vectors;
                        if (!variant) {
                            const u16 wanted = full ? 0 : static_cast<u16>((mode + 1) % 6);
                            check(original.ram.read16(XTR_EXTRA_VIEW_CONFIG + 6) == wanted, "Original camera tie order differed");
                        }
                    }
                }

    for (const u16 enabled : {0, 1})
        for (const u16 checkpoints : {0, 16})
            for (const u16 mode : {0xffff, 255, 0})
                for (unsigned sample = 0; sample < 8; ++sample) {
                    auto expected = original.initialize(XTR_CAR_FIELD_END, frames);
                    auto actual = native.initialize(XTR_CAR_FIELD_END, frames);
                    for (auto* fixture : {&original, &native}) {
                        initialize_extra(*fixture, sample, mode, 1, sample % 4);
                        fixture->ram.write16(XTR_EXTRA_VIEW_CONFIG, enabled);
                        fixture->ram.write16(0x8e1f9e, checkpoints);
                        fixture->runtime.push32(fixture == &original ? expected : actual, done);
                    }
                    original.run_to(expected, {done, 0x91758a});
                    step_car(actual, native.memory);
                    compare_view(original, native, expected, actual, XTR_CAR_FIELD_END, frames++);
                }
    check(following && complete && neighbors && axis && diagonal, "Extra-view fixtures omitted a camera path");
    std::printf("%u extra camera updates (%u follow, %u full scans, %u neighbor scans) and %u frame ends matched\n",
                calls, following, complete, neighbors, frames);
}

void check_camera_start(Fixture& original, Fixture& native) {
    unsigned cases = 0;
    for (u16 views = 1; views <= XTR_RACE_MAX_LOCAL_VIEWS; ++views)
        for (unsigned sample = 0; sample < 32; ++sample) {
            auto expected = original.initialize(XTR_CAR_VIEW_SETUP, sample);
            auto actual = native.initialize(XTR_CAR_VIEW_SETUP, sample);
            for (auto* f : {&original, &native}) {
                f->ram.write16(XTR_RACE_LOCAL_VIEWS, views);
                initialize_extra(*f, sample * 2 + 1, 2, 0xf001, sample % 4);
            }
            original.run_to(expected, {XTR_CAR_ROSTER_SETUP});
            check(run_native_frame(actual, [&](auto* frame) { return xtr_car_open_extra_view(frame, native.memory); }),
                  "Native rejected the opening camera");
            compare_view(original, native, expected, actual, XTR_CAR_VIEW_SETUP, cases++);
        }
    std::printf("%u opening camera setups matched across all local layouts\n", cases);
}

void check_camera_options(Fixture& original, Fixture& native) {
    constexpr u32 done = 0x17000, update = 0x917120, layout = 0x91ae64, text = 0x91da14;
    constexpr u32 order = 0x8e1efa, edge_state = 0x912c16, dirty = 0x8e1476;
    constexpr u32 tall = 0x8e1432, step_y = 0x8e1426;
    constexpr std::array options{XTR_CAMERA_CYCLE, XTR_CAMERA_RESET, XTR_CAMERA_ROTATE_LEFT,
                                XTR_CAMERA_ROTATE_RIGHT, XTR_CAMERA_ZOOM_IN, XTR_CAMERA_ZOOM_OUT,
                                XTR_CAMERA_PREVIOUS, XTR_CAMERA_NEXT};
    original.ram.add_ram(0xdff000, 0x1000, RegionKind::Fast);
    unsigned cases = 0, relayouts = 0, updates = 0;
    for (const auto option : options)
        for (const u16 local : {1, 4})
            for (const u16 enabled : {0, 1})
                for (const u16 mode : {0xffff, 2})
                    for (const u16 points : {3, 6})
                        for (const bool edge : {false, true})
                            for (unsigned sample = 0; sample < 7; ++sample) {
                                constexpr int pan[]{-21, -20, -18, 0, 249, 250, 252};
                                constexpr int yaw[]{-712, -8, 0, 360, -512, -256, 0};
                                auto expected = original.initialize(option, cases);
                                expected.a[6] = 0xdff000;
                                for (auto* f : {&original, &native}) {
                                    auto& ram = f->ram;
                                    initialize_extra(*f, sample, mode, 1, 0);
                                    ram.write16(XTR_EXTRA_VIEW_CONFIG, enabled);
                                    ram.write16(XTR_EXTRA_VIEW_CONFIG + 8, static_cast<u16>(pan[sample]));
                                    ram.write16(XTR_EXTRA_VIEW_CONFIG + 10, static_cast<u16>(pan[sample] * 8));
                                    ram.write16(XTR_EXTRA_VIEW_CONFIG + 12, static_cast<u16>(yaw[sample]));
                                    ram.write16(XTR_RACE_LOCAL_VIEWS, local);
                                    ram.write16(extra_count, points);
                                    ram.write16(edge_state, edge);
                                    ram.write16(dirty, 0);
                                    ram.write16(tall, sample & 1);
                                    ram.write16(step_y, (sample & 1) ? 1 : 2);
                                    ram.write16(0x91b30a, 0); // Renderer has reached the idle boundary.
                                    ram.write16(driver_count, 3);
                                    ram.write32(XTR_EXTRA_VIEW_CONFIG + 2, car);
                                    ram.write16(car + 0xaa, sample % 3 + 1);
                                    for (unsigned place = 0; place < 3; ++place)
                                        ram.write16(order + 4 * place, (place + 3 - sample % 3) % 3 + 1);
                                }
                                original.runtime.push32(expected, done);
                                original.run_to(expected, {done, update, layout, text});
                                const auto change = xtr_change_extra_view(native.memory, option, edge);
                                const bool relayout = original.ram.read16(XTR_EXTRA_VIEW_CONFIG) != enabled;
                                check(change == (relayout ? XTR_CAMERA_RELAYOUT : expected.pc == done ?
                                              XTR_CAMERA_UNCHANGED : XTR_CAMERA_UPDATED), "Original camera action differs");
                                relayouts += relayout;
                                updates += change == XTR_CAMERA_UPDATED;
                                for (const auto [base, bytes] : {std::pair{u32(XTR_EXTRA_VIEW_RECORD), 0xe2u},
                                        std::pair{u32(XTR_EXTRA_VIEW_CONFIG), 14u}, std::pair{dirty, 2u},
                                        std::pair{tall, 2u}, std::pair{step_y, 2u}})
                                    for (unsigned i = 0; i < bytes; ++i)
                                        check(original.ram.read8(base + i) == native.ram.read8(base + i),
                                              "Original camera option data differs");
                                ++cases;
                            }
    check(relayouts && updates, "Camera option fixtures missed a display change");
    std::printf("%u camera options matched (%u layout changes and %u camera updates)\n", cases, relayouts, updates);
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
        check_dispatch(original, native);
        check_flight(original, native);
        check_spin_and_contact(original, native);
        check_car_loop(original, native);
        check_return_drive(original, native);
        check_recovery_holds(original, native);
        check_recovery_drop(original, native);
        check_wrong_way(original, native);
        Fixture view_original(image), view_native(image);
        generated::install_blocks(view_original.runtime.blocks());
        check_extra_view(view_original, view_native);
        check_camera_start(view_original, view_native);
        check_camera_options(view_original, view_native);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    } catch (const FatalError& error) {
        std::fprintf(stderr, "%s at %06x\n", error.reason, error.address);
    } catch (const GuestFault& error) {
        std::fprintf(stderr, "Guest fault %u at %06x\n", unsigned(error.vector), error.address);
    }
    return 1;
}
