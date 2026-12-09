#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "race_arena.h"
#include "race_standings.h"
#include "race_hit_step.h"
#include "race_ram.h"
#include "race_results.h"
#include "amiga_recomp/fragment_68020.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 cars = 0x8e16da, car_stride = 0xe2, standings = 0x8e1efa, distances = 0x8e1f1a;
constexpr u32 state = 0x90fa10, delay = 0x90fa0e, notice = 0x90f9a8, interval = 0x8e1536;
constexpr u32 first_strip = 0x30010, second_strip = 0x39010, strip_bytes = 0x8800, stack = 0x14100, stop = 0x11200;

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
            check(first && ram.host_ptr(address + bytes - 1) == first + bytes - 1, "Noncontiguous arena fixture");
            return first;
        },
        0x8e2d7c, 0x908000, 0x8e38bc,
    };

    explicit Fixture(const xtr::ProgramImage& image) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
    }

    void initialize(unsigned count, u16 rows, bool split, bool extra, u16 finish_state, unsigned seed) {
        std::fill_n(ram.host_ptr(first_strip - 16), strip_bytes, 0x63);
        std::fill_n(ram.host_ptr(second_strip - 16), strip_bytes, 0xbc);
        std::fill_n(ram.host_ptr(cars), 8 * car_stride, 0x77);
        std::fill_n(ram.host_ptr(notice), 64, 0x51);
        ram.write16(0x8e1422, static_cast<u16>(count));
        ram.write16(0x8e142c, rows);
        ram.write16(0x8e1416, split ? 1 : 0);
        ram.write16(0x8e1418, 3);
        ram.write16(0x8e141c, static_cast<u16>(std::min(count, 4u)));
        ram.write16(0x8e1ecc, extra ? 1 : 0);
        ram.write32(0x8e1494, first_strip);
        ram.write32(0x8e1490, second_strip);
        ram.write16(0x91b720, seed % 2 ? 0xff6a : 7);
        for (unsigned i = 0; i < 8; ++i)
            ram.write8(0x91b722 + i, i & 1 ? 0x80 : static_cast<u8>(seed + i * 4));
        ram.write16(state, finish_state);
        ram.write16(delay, 0x135);
        ram.write16(interval, 3);
        ram.write16(0x8e1404, 2);
        ram.write16(0x8e1406, 5);
        ram.write16(0x8e1408, 3);
        for (unsigned i = 0; i < 8; ++i) {
            const u32 address = cars + i * car_stride;
            ram.write16(address + 2, static_cast<u16>(i < count && !(i & 1u)));
            ram.write16(address + 0x32, static_cast<u16>(i + (split ? 3 : 0)));
            ram.write16(address + 0x80, 20);
            ram.write16(address + 0xaa, static_cast<u16>((i + 3u) % 8u + 1u));
            ram.write16(address + 0xb2, 0);
            ram.write16(address + 0xe0, static_cast<u16>((i + seed) % 5u));
            ram.write32(standings + 4 * ((i + 3u) % 8u), ((i + 1u) << 16) | (i < count ? 1001u : 0u));
            ram.write32(distances + 4 * (i + 1), seed % 3 ? i % 4 : 100 - i);
        }
    }

    void run_original(M68kState& cpu, bool push_return = true, u32 end = stop) {
        if (push_return) runtime.push32(cpu, end);
        for (unsigned i = 0; i < 22000; ++i) {
            if (cpu.pc == end) return;
            if (cpu.pc == 0x91ca64) {
                // This is the existing standalone notice boundary. The
                // original caller is exercised, while the native build
                // stores the four words instead of drawing Amiga planes.
                const auto icon = static_cast<u16>(cpu.d[4]);
                const auto player = static_cast<u16>(cpu.d[7]);
                check(player < 8, "Original finish selected an invalid notice player");
                sem::logic_flags16(cpu, icon);
                if (!(icon & 0x8000u))
                    for (unsigned reg = 4; reg < 8; ++reg)
                        ram.write16(notice + 8 * player + 2 * (reg - 4), static_cast<u16>(cpu.d[reg]));
                cpu.pc = runtime.pop32(cpu);
            } else {
                runtime.step_block(cpu);
            }
        }
        throw std::runtime_error("Original arena route exceeded its instruction bound");
    }
};

void compare_memory(Fixture& original, Fixture& native, unsigned sample) {
    const std::array regions{
        std::pair{0x8e1408u, 2u}, std::pair{cars, 8u * car_stride}, std::pair{standings, 32u},
        std::pair{state - 2, 4u}, std::pair{notice, 64u}, std::pair{interval, 2u},
        std::pair{first_strip - 16, strip_bytes}, std::pair{second_strip - 16, strip_bytes},
        std::pair{0x91b722u, 8u}, std::pair{0x9217c9u, 12u},
    };
    for (const auto [address, length] : regions)
        for (u32 i = 0; i < length; ++i) {
            const auto old_value = original.ram.read8(address + i), new_value = native.ram.read8(address + i);
            if (old_value == new_value) continue;
            std::fprintf(stderr, "Arena fixture %u at %06x: %02x, expected %02x\n", sample, address + i,
                         new_value, old_value);
            throw std::runtime_error("Arena state differs");
        }
}

M68kState fixture_cpu(u32 entry, unsigned sample) {
    M68kState cpu{};
    for (unsigned r = 0; r < 8; ++r) {
        cpu.d[r] = 0x4370620au + r * 0x70009u + sample;
        cpu.a[r] = 0x957400u + 4 * r;
    }
    cpu.a[7] = stack;
    cpu.pc = entry;
    cpu.set_ccr(static_cast<u8>(sample & 31u));
    return cpu;
}

void compare_abi(const M68kState& original, const M68kState& native, u32 entry, unsigned sample) {
    for (unsigned r = 0; r < 8; ++r) {
        if (original.d[r] == native.d[r] && original.a[r] == native.a[r]) continue;
        std::fprintf(stderr, "Arena %06x case %u register %u D/A %08x/%08x, expected %08x/%08x\n",
                     entry, sample, r, native.d[r], native.a[r], original.d[r], original.a[r]);
        throw std::runtime_error("Arena registers differ");
    }
    if (original.ccr() != native.ccr()) {
        std::fprintf(stderr, "Arena %06x case %u flags %02x, expected %02x\n", entry, sample, native.ccr(), original.ccr());
        throw std::runtime_error("Arena flags differ");
    }
}

void check_finish(Fixture& original, Fixture& native) {
    unsigned sample = 0, finished = 0, locked = 0, progressed = 0;
    for (const unsigned count : {1u, 2u, 4u, 8u})
        for (const u16 rows : {9, 120})
            for (const bool split : {false, true})
                for (const bool extra : {false, true})
                    for (const u16 finish_state : {0, 1, 0xffff}) {
                        original.initialize(count, rows, split, extra, finish_state, sample);
                        native.initialize(count, rows, split, extra, finish_state, sample);
                        auto actual = fixture_cpu(0x9134a0, sample), expect = actual;
                        original.run_original(expect);
                        bool completed;
                        check(run_native_frame(actual, [&](auto* frame) {
                            return xtr_hit_finish_arena(frame, native.memory, &completed);
                        }), "Native finish rejected a valid arena");
                        compare_memory(original, native, sample);
                        compare_abi(expect, actual, 0x9134a0, sample++);
                        check(completed == !finish_state, "Arena finish was accepted twice or refused prematurely");
                        if (completed) {
                            ++finished;
                            unsigned winner = 0;
                            for (unsigned i = 0; i < count; ++i) {
                                winner += original.ram.read16(notice + i * 8) == 0;
                                check(original.ram.read16(cars + i * car_stride + 0xb2) == 0xffff, "Car not marked finished");
                            }
                            check(winner == 1, "Arena finish did not choose one winner");
                            const auto step = xtr_results_tick(native.ram.read16(state), native.ram.read16(delay), 8120, 0);
                            check(step.action == XTR_RESULTS_WAIT && step.countdown == 199,
                                  "Arena result delay did not enter the existing results sequence");
                            ++progressed;
                        } else {
                            ++locked;
                        }
                    }
    std::printf("%u arena finishes matched (%u accepted and waiting for results, %u locked)\n", sample, progressed, locked);
    check(finished && locked && progressed == finished, "Arena finish fixtures missed a result path");
}

void check_helpers(Fixture& original, Fixture& native) {
    unsigned sample = 0, published = 0;
    for (const u32 entry : {0x917c0cu, 0x91b634u, 0x91cb38u})
        for (const unsigned count : {1u, 2u, 4u})
            for (const u16 rows : {2, 81, 120})
                for (const bool extra : {false, true})
                    for (const u16 refresh : {0, 1, 2}) {
                        const u16 finish_state = refresh == 2 ? 1 : 0;
                        original.initialize(count, rows, false, extra, finish_state, sample);
                        native.initialize(count, rows, false, extra, finish_state, sample);
                        for (auto* fixture : {&original, &native})
                            fixture->ram.write16(interval, refresh == 0 ? 0 : 1);
                        auto actual = fixture_cpu(entry, sample);
                        xtr_callback_word(&actual.d[7], static_cast<u16>(sample % count));
                        auto expect = actual;
                        original.run_original(expect);
                        if (entry == 0x917c0c) {
                            const auto result = xtr_update_arena_progress(native.memory);
                            check(result == (refresh == 0 ? XTR_ARENA_PROGRESS_PUBLISH :
                                            refresh == 1 ? XTR_ARENA_PROGRESS_WAIT : XTR_ARENA_PROGRESS_LOCKED),
                                  "Arena progress cadence differs");
                            if (result == XTR_ARENA_PROGRESS_PUBLISH) {
                                xtr_assign_race_places(native.memory);
                                ++published;
                            }
                        } else if (entry == 0x91b634) {
                            check(run_native_frame(actual, [&](auto* frame) {
                                return xtr_hit_update_edge(frame, native.memory);
                            }), "Native edge marker refused a valid view");
                            compare_abi(expect, actual, entry, sample);
                        } else {
                            check(run_native_frame(actual, [&](auto* frame) {
                                return xtr_hit_clear_notice(frame, native.memory);
                            }), "Native strip clear refused a valid view");
                            compare_abi(expect, actual, entry, sample);
                        }
                        compare_memory(original, native, sample++);
                    }
    std::printf("%u arena helpers matched (%u score publications)\n", sample, published);
}

void check_car_credit(Fixture& original, Fixture& native) {
    enum Scenario { regular, protected_car, self_hit, capped, ordinary, match_point, match_muted,
                    match_no_sample, win, locked, wrap, cases };
    unsigned sample = 0, finished = 0, warnings = 0, rollbacks = 0;
    for (const bool self_higher : {false, true})
        for (unsigned scenario = 0; scenario < cases; ++scenario)
            for (const bool extra : {false, true})
                for (const u16 rows : {9, 81}) {
                    const u32 owner = self_higher ? cars : cars + car_stride;
                    const u32 victim = scenario == self_hit ? owner : self_higher ? cars + car_stride : cars;
                    const u16 initial_hits = scenario == win || scenario == locked ? 8 :
                        scenario == match_point || scenario == match_muted || scenario == match_no_sample ? 7 :
                        scenario == wrap ? 0xffff : 2;
                    for (auto* fixture : {&original, &native}) {
                        fixture->initialize(2, rows, false, extra, scenario == locked ? 1 : 0, sample);
                        auto& ram = fixture->ram;
                        ram.write16(0x8e1540, scenario == regular ? 1 : 0x8000);
                        ram.write16(victim + 0x2c, scenario == protected_car ? 0xfffb : 0);
                        ram.write16(owner + 0xe0, initial_hits);
                        ram.write16(0x90fa18, 9);
                        ram.write8(owner + 0xd0 + ram.read16(victim + 0x32),
                                   scenario == capped ? 99 : scenario == wrap ? 0xff : 17);
                        ram.write8(0x920300, scenario == match_muted ? 0 : 1);
                        ram.write8(0x9202b1, 0x72);
                        ram.write32(0x9217de, scenario == match_no_sample ? 0 : 0x136000);
                        std::fill_n(ram.host_ptr(0x9217c9), 12, 0xb5);
                    }
                    const u32 entry = self_higher ? 0x913f36 : 0x913e20;
                    const u32 end = self_higher ? 0x9141a4 : stop;
                    auto actual = fixture_cpu(entry, sample);
                    actual.a[1] = self_higher ? victim : owner;
                    actual.a[4] = self_higher ? owner : victim;
                    auto expect = actual;
                    original.run_original(expect, !self_higher, end);

                    if (!self_higher) native.runtime.push32(actual, end);
                    struct CreditProbe { XtrEffectMemory memory; bool win; } probe{native.memory, scenario == win};
                    const XtrHitHooks hooks{
                        &probe,
                        [](void* context, XtrCallbackState* frame, u32 function, u32 ret) {
                            const auto& p = *static_cast<CreditProbe*>(context);
                            check(function == XTR_HIT_ARENA_FINISH, "Unexpected arena credit callback");
                            frame->a[7] -= 4;
                            xtr_ram_write32(p.memory, frame->a[7], ret);
                            bool complete;
                            check(xtr_hit_finish_arena(frame, p.memory, &complete), "Native credit finish rejected a valid arena");
                            check(complete == p.win, "Native credit finish accepted the wrong hit");
                            frame->pc = xtr_ram_read32(p.memory, frame->a[7]);
                            frame->a[7] += 4;
                            return true;
                        },
                        nullptr,
                    };
                    check(run_native_frame(actual, [&](auto* frame) {
                        return xtr_hit_airborne_credit(frame, native.memory, &hooks);
                    }) == XTR_HIT_OK, "Native credit did not finish");
                    check(actual.pc == expect.pc, "Arena contact continued to the wrong address");
                    compare_memory(original, native, sample);
                    compare_abi(expect, actual, entry, sample++);
                    finished += scenario == win && original.ram.read16(delay) == 200;
                    warnings += scenario == match_point && original.ram.read8(0x9217ca) == 0x72;
                    rollbacks += scenario == locked && original.ram.read16(owner + 0xe0) == initial_hits;
                }
    check(finished && warnings && rollbacks, "Car credit fixtures missed a finish, warning or rollback");
    std::printf("%u airborne credit tails matched (%u wins, %u cues, %u rollbacks)\n",
                sample, finished, warnings, rollbacks);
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
        check_finish(original, native);
        check_helpers(original, native);
        check_car_credit(original, native);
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
