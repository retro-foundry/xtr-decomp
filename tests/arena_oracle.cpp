#include "blocks.hpp"
#include "program_image.hpp"
#include "race_arena_abi.hpp"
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

    void run_original(M68kState& cpu) {
        runtime.push32(cpu, stop);
        for (unsigned i = 0; i < 22000; ++i) {
            if (cpu.pc == stop) return;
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
        std::pair{0x91b722u, 8u},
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
                        check(xtr::finish_arena(actual, native.memory, completed), "Native finish rejected a valid arena");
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
                        xtr::effect_word(actual.d[7], static_cast<u16>(sample % count));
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
                            check(xtr::update_race_edge_markers(actual, native.memory), "Native edge marker refused a valid view");
                            compare_abi(expect, actual, entry, sample);
                        } else {
                            check(xtr::clear_race_notice_strip(actual, native.memory), "Native strip clear refused a valid view");
                            compare_abi(expect, actual, entry, sample);
                        }
                        compare_memory(original, native, sample++);
                    }
    std::printf("%u arena helpers matched (%u score publications)\n", sample, published);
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
