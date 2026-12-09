#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "race_match_control.h"
#include "amiga_recomp/fragment_68020.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stack = 0x15000, stop = 0x17100, display = 0x19000, strip1 = 0x20000, strip2 = 0x27000;
constexpr u32 roster = 0x8e16da, car_bytes = 0xe2, packed = 0x912c1e, cue_address = 0x9202b0;
constexpr u32 art = 0x90d8c4, colors = 0x90ecc8, save = 0x90ed08, draw = 0x91f570;
constexpr u32 rows_address = 0x8e142c, views_address = 0x8e141c, redraw = 0x8e1476;

void check(bool condition, const char* problem) {
    if (!condition) throw std::runtime_error(problem);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrEffectMemory memory{&ram, [](void* context, u32 address, u32 size) {
        auto& memory = *static_cast<GuestMemory*>(context);
        auto* start = memory.host_ptr(address);
        check(start && start + size - 1 == memory.host_ptr(address + size - 1), "Noncontiguous countdown fixture");
        return start;
    }, 0, 0, 0};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
    }

    M68kState initialize_cpu(u32 entry, unsigned sample, u16 argument) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x5816f32cu + 0x35717du * i + 19473u * sample;
            cpu.a[i] = 0x76cb00u + 0x1822u * i;
        }
        cpu.d[0] = (cpu.d[0] & 0xffff0000u) | argument;
        cpu.a[7] = stack;
        cpu.pc = entry;
        cpu.set_ccr(static_cast<u8>(sample & 31u));
        runtime.push32(cpu, stop);
        return cpu;
    }

    void initialize_grid(unsigned count, unsigned humans, u16 phase, u16 ticks, unsigned pattern) {
        ram.write16(0x8e1422, static_cast<u16>(count));
        ram.write16(0x90ecc4, phase);
        ram.write16(0x90ecc6, ticks);
        for (unsigned i = 0; i < 8; ++i) {
            const auto car = roster + i * car_bytes;
            // A human marker after the first computer must not restart sampling.
            ram.write16(car + 2, i < humans || i == humans + 1 ? 1 : 0);
            ram.write16(car + 4, static_cast<u16>(10 + i));
            ram.write16(car + 6, pattern == 5 ? 0x8000 : (pattern == 6 ? 9 : 0));
            ram.write16(car + 8, static_cast<u16>(40 + i));
            ram.write8(car + 0xb4, static_cast<u8>(0xd0 + i));
            ram.write8(packed + 7 - i, static_cast<u8>(26 + 6 * i + ((pattern >> (i % 3)) & 1u)));
        }
        ram.write8(cue_address, 0x61);
    }

    void initialize_graphics(u16 views, u16 rows) {
        ram.write16(views_address, views);
        ram.write16(rows_address, rows);
        ram.write16(redraw, 0x3412);
        ram.write32(0x8e1494, strip1);
        ram.write32(0x8e1490, strip2);
        ram.write32(0x8e1450, display);
        ram.write16(art - 2, 0x8765);
        const u32 size = views * rows * 16u;
        for (u32 i = 0; i < size; ++i) {
            ram.write8(strip1 + i, static_cast<u8>(0x5fu ^ (i * 7)));
            ram.write8(strip2 + i, static_cast<u8>(0x3eu ^ (i * 11)));
        }
        for (u32 i = 0; i < 0xc4; ++i) {
            ram.write8(draw + i, static_cast<u8>(13u * i + 29u));
            ram.write8(display + i + 10, static_cast<u8>(11u * i + 67u));
        }
        for (u32 i = 0; i < 64; ++i) ram.write8(save + i, static_cast<u8>(5u * i + 41u));
    }
};

void compare(Fixture& original, Fixture& native, u32 entry, unsigned sample, u16 argument) {
    auto expected = original.initialize_cpu(entry, sample, argument);
    auto actual = native.initialize_cpu(entry, sample, argument);
    for (unsigned i = 0; i < 4096 && expected.pc != stop; ++i) original.runtime.step_block(expected);
    check(expected.pc == stop, "Original countdown entry did not return");
    check(run_native_frame(actual, [&](auto* frame) { return xtr_match_start_signal(frame, native.memory); }),
          "Native countdown rejected a valid fixture");
    actual.pc = native.runtime.pop32(actual);
    if (expected.pc != actual.pc || expected.ccr() != actual.ccr()) {
        std::fprintf(stderr, "Entry %06x sample %u CCR %02x expected %02x\n",
                     entry, sample, actual.ccr(), expected.ccr());
        throw std::runtime_error("Countdown flags or continuation mismatch");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (expected.d[i] == actual.d[i] && expected.a[i] == actual.a[i]) continue;
        std::fprintf(stderr, "Entry %06x sample %u register %u D/A %08x/%08x expected %08x/%08x\n",
                     entry, sample, i, actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
        throw std::runtime_error("Countdown scratch register mismatch");
    }
}

void compare_ram(const Fixture& original, const Fixture& native, u32 begin, u32 size) {
    for (u32 i = 0; i < size; ++i) {
        if (original.ram.peek8(begin + i) == native.ram.peek8(begin + i)) continue;
        std::fprintf(stderr, "Countdown RAM %06x actual %02x expected %02x\n", begin + i,
                     native.ram.peek8(begin + i), original.ram.peek8(begin + i));
        throw std::runtime_error("Countdown memory mismatch");
    }
}

void compare_grid(Fixture& original, Fixture& native) {
    unsigned cases = 0, boosted = 0;
    for (unsigned count = 1; count <= 8; ++count)
        for (unsigned humans = 0; humans <= count; ++humans)
            for (const u16 phase : {0xffff, 0, 1, 2})
                for (const u16 ticks : {0xfffe, 0, 5, 6, 7, 100})
                    for (unsigned pattern = 0; pattern < 8; ++pattern) {
                        original.initialize_grid(count, humans, phase, ticks, pattern);
                        native.initialize_grid(count, humans, phase, ticks, pattern);
                        compare(original, native, XTR_MATCH_SAMPLE_GRID, cases++, 0);
                        compare_ram(original, native, roster, 8 * car_bytes);
                        compare_ram(original, native, packed, 8);
                        for (unsigned i = 0; i < humans; ++i) boosted += native.ram.peek16(roster + i * car_bytes + 8) == 220;
                    }
    for (unsigned cue = 0; cue < 256; ++cue) {
        original.initialize_grid(4, 1, 1, 5, 0);
        native.initialize_grid(4, 1, 1, 5, 0);
        compare(original, native, XTR_MATCH_START_CUE, cue, static_cast<u16>(0xc800u | cue));
        compare_ram(original, native, roster, 8 * car_bytes);
        compare_ram(original, native, cue_address, 1);
        check(native.ram.peek8(cue_address) == cue, "Missing countdown cue");
    }
    check(boosted != 0, "Launch fixtures missed boost");
    std::printf("%u launch grid fields matched (%u boost awards), plus all 256 cue bytes\n", cases, boosted);
}

void compare_graphics(Fixture& original, Fixture& native) {
    unsigned draws = 0, clears = 0, round_trips = 0;
    for (const u16 views : {1, 2, 4, 8})
        for (const u16 rows : {68, 126, 192}) {
            original.initialize_graphics(views, rows);
            native.initialize_graphics(views, rows);
            const auto buffers_match = [&] {
                compare_ram(original, native, strip1, views * rows * 16u);
                compare_ram(original, native, strip2, views * rows * 16u);
                compare_ram(original, native, art - 2, 2 + 5 * 1024);
                compare_ram(original, native, draw, 0xc4);
                compare_ram(original, native, display + 10, 0xc4);
                compare_ram(original, native, colors, 128);
                compare_ram(original, native, redraw, 2);
            };
            for (u16 signal = 0; signal < 5; ++signal) {
                compare(original, native, XTR_MATCH_SHOW_SIGNAL, draws++, signal);
                buffers_match();
            }
            compare(original, native, XTR_MATCH_CLEAR_SIGNAL, clears++, 0xbeef);
            buffers_match();
            const u16 old_color = native.ram.peek16(draw);
            const u16 old_second_color = native.ram.peek16(draw + 0x84);
            compare(original, native, XTR_MATCH_INSTALL_LIGHTS, round_trips, 0x1234);
            buffers_match();
            check(native.ram.peek16(art - 2) == 0, "Palette installation did not paint signal zero");
            compare(original, native, XTR_MATCH_RESTORE_LIGHTS, round_trips++, 0xca01);
            buffers_match();
            check(native.ram.peek16(draw) == old_color && native.ram.peek16(draw + 0x84) == old_second_color &&
                  native.ram.peek16(redraw) == 1, "Palette restoration did not restore the colors and redraw flag");
        }
    std::printf("%u countdown paints, %u clears and %u palette round trips matched\n", draws, clears, round_trips);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored Race.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        compare_grid(original, native);
        compare_graphics(original, native);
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
