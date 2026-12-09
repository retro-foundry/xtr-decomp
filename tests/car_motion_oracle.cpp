#include "blocks.hpp"
#include "program_image.hpp"
#include "race_car_motion_abi.hpp"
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

void check_dispatch(Fixture& original, Fixture& native) {
    constexpr u32 entry = xtr::car_motion_dispatch;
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
            check(xtr::dispatch_car_motion(actual, native.memory), "Native refused an authored car mode");
            compare(original, native, expected, actual, entry, count++);
        }
    }
    std::printf("%u car motion dispatches matched (19 authored modes)\n", count);
}

void check_flight(Fixture& original, Fixture& native) {
    struct FlightCase { u16 height, velocity, phase; bool direct; u32 route; };
    constexpr u32 traction = xtr::car_traction, airborne = xtr::car_motion_propose, landed = xtr::car_reset_mode;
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
            const u32 entry = c.direct ? xtr::car_land_bounce : xtr::car_flight;
            auto expected = original.initialize(entry, count);
            auto actual = native.initialize(entry, count);
            for (auto* fixture : {&original, &native}) {
                fixture->ram.write16(car + 6, c.height);
                fixture->ram.write16(car + 8, c.velocity);
                fixture->ram.write16(car + 0xa, c.phase);
                fixture->ram.write8(car + 0xb4, static_cast<u8>(variation + 20));
            }
            original.run_to(expected, {traction, airborne, landed});
            xtr::update_car_flight(actual, native.memory);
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
                auto expected = original.initialize(xtr::car_spin, spins);
                auto actual = native.initialize(xtr::car_spin, spins);
                for (auto* fixture : {&original, &native}) {
                    fixture->ram.write32(car + 6, speed);
                    fixture->ram.write16(car + 0xa, reverse);
                    fixture->ram.write32(car + 0x5c, heading);
                }
                original.run_to(expected, {xtr::car_reset_mode, xtr::car_traction});
                xtr::update_car_spin(actual, native.memory);
                compare(original, native, expected, actual, xtr::car_spin, spins++);
                if (expected.pc == xtr::car_reset_mode) {
                    ++ends;
                    original.run_to(expected, {xtr::car_traction});
                    xtr::reset_car_motion_mode(actual, native.memory);
                    compare(original, native, expected, actual, xtr::car_reset_mode, spins);
                    check(native.ram.read16(car + 4) == 0, "Spin did not restore ground mode");
                }
            }
    for (const u16 window : {0, 1, 250, 0xffff})
        for (unsigned sample = 0; sample < 16; ++sample) {
            auto expected = original.initialize(xtr::car_contact_dispatch, sample);
            auto actual = native.initialize(xtr::car_contact_dispatch, sample);
            original.ram.write16(car + 0xcc, window);
            native.ram.write16(car + 0xcc, window);
            original.run_to(expected, {xtr::car_motion_commit, xtr::car_wall_sweep});
            xtr::dispatch_car_contact(actual, native.memory);
            if (actual.pc == xtr::car_wall_sweep) {
                native.runtime.push32(actual, xtr::car_motion_commit);
                check(original.ram.read32(expected.a[7]) == native.ram.read32(actual.a[7]), "Wall return differs");
            }
            compare(original, native, expected, actual, xtr::car_contact_dispatch, routes++);
            quiet += actual.pc == xtr::car_motion_commit && native.ram.read16(car + 4) == 19;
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
                auto expected = original.initialize(xtr::car_frame_start, frames);
                auto actual = native.initialize(xtr::car_frame_start, frames);
                for (auto* fixture : {&original, &native}) {
                    fixture->ram.write16(finish_request, locked);
                    fixture->ram.write16(driver_count, drivers);
                    fixture->ram.write32(frame_tick, clock);
                }
                original.runtime.push32(expected, stop);
                native.runtime.push32(actual, stop);
                original.run_to(expected, {xtr::car_driver_start, stop});
                const auto result = xtr::begin_car_frame(actual, native.memory);
                check(result != xtr::CarFrameStatus::error, "Authored car roster was rejected");
                if (result == xtr::CarFrameStatus::finished) actual.pc = native.runtime.pop32(actual);
                check((expected.pc == stop) == (locked == 1), "Car frame fixture missed the exit gate");
                denied_frames += expected.pc == stop;
                compare(original, native, expected, actual, xtr::car_frame_start, frames++);
            }

    constexpr std::array<u32, 16> routes = {0x915646, 0x9152a4, 0x915304, 0x915304, 0x915362, 0x91548a,
        0x91554a, 0x91554a, 0x9153fa, 0x9154ea, 0x9155a8, 0x9155a8, 0x915646, 0x9152a4, 0x915304, 0x915304};
    for (const u16 mode : {0, 11, 12, 19})
        for (const u16 clearance : {0, 3, 4, 0xffff})
            for (const u16 finished : {0, 1, 0xffff})
                for (const u16 notice : {0, 0xffff})
                    for (unsigned mask = 0; mask < 32; ++mask) {
                        auto expected = original.initialize(xtr::car_driver_start, inputs);
                        auto actual = native.initialize(xtr::car_driver_start, inputs);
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
                        check(xtr::prepare_car_driver(actual, native.memory), "Authored driver input index was rejected");
                        native.runtime.push32(actual, actual.d[7]);
                        compare(original, native, expected, actual, xtr::car_driver_start, inputs++);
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
                    auto expected = original.initialize(xtr::car_driver_end, laps);
                    auto actual = native.initialize(xtr::car_driver_end, laps);
                    const u32 saved = 0x536f0000u | remaining;
                    for (auto* fixture : {&original, &native}) {
                        fixture->ram.write16(car + 0xa2, lap);
                        fixture->ram.write16(car + 0xb2, finished);
                        fixture->ram.write16(car + 0x9a, clock);
                    }
                    original.runtime.push32(expected, saved);
                    native.runtime.push32(actual, saved);
                    original.run_to(expected, {xtr::car_driver_start, xtr::car_frame_end});
                    xtr::finish_car_driver(actual, native.memory, native.runtime.pop32(actual));
                    compare(original, native, expected, actual, xtr::car_driver_end, laps++);
                    capped += original.ram.read16(car + 0x9a) == 0xfffc;
                }
    check(denied_frames && exit_edges && forced && capped, "Car loop fixtures missed an exit, forced input or elapsed-clock clamp");
    std::printf("%u car frame starts (%u finished), %u input steps (%u finish requests, %u forced), "
                "%u lap clocks (%u capped) matched\n", frames, denied_frames, inputs, exit_edges, forced, laps, capped);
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
