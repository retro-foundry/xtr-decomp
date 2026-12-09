#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "race_display_config.h"
#include "race_display_scratch.h"
#include "amiga_recomp/fragment_68020.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stack = 0x15000, stop = 0x17100, display = 0x20000, sprites = 0x30003;
constexpr u32 strip1 = 0x50000, strip2 = 0x58000, sky_base = 0x60000, ground_base = 0x61000;
constexpr u32 draw_bank = 0x812342;

void check(bool pass, const char* reason) {
    if (!pass) throw std::runtime_error(reason);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrEffectMemory memory{&ram, [](void* opaque, u32 address, u32 count) {
        auto& ram = *static_cast<GuestMemory*>(opaque);
        auto* start = ram.host_ptr(address);
        check(start && ram.host_ptr(address + count - 1) == start + count - 1, "Noncontiguous display fixture");
        return start;
    }, 0, 0, 0};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
    }

    void seed(u32 address, u32 size, unsigned sample) {
        auto* p = ram.host_ptr(address);
        for (u32 i = 0; i < size; ++i)
            p[i] = static_cast<u8>((address >> 8) + sample + 0x83u * i + 0x46u * (i >> 8));
    }

    M68kState initialize(u32 entry, unsigned sample) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x752b34c4u + 0x107a43u * i + sample * 13u;
            cpu.a[i] = 0x810014u + 0x5aeu * i;
        }
        cpu.a[2] = display;
        cpu.a[3] = draw_bank;
        cpu.a[7] = stack;
        cpu.pc = entry;
        cpu.set_ccr(static_cast<u8>(sample & 31));
        runtime.push32(cpu, stop);
        return cpu;
    }

    void display_inputs(u16 total, bool tall, u16 profile, bool short_tail, unsigned sample) {
        const u16 views = static_cast<u16>(1 + (sample / 2) % 4);
        const u16 rows = static_cast<u16>(8 + (sample * 7) % 120);
        ram.write16(0x8e142c, rows);
        ram.write16(0x8e142e, total);
        ram.write16(0x8e141c, views);
        ram.write16(0x8e1ecc, sample & 1u);
        ram.write16(0x8e1432, tall);
        ram.write16(0x8e1434, static_cast<u16>(24 + sample % 23));
        ram.write16(0x8e143e, profile);
        ram.write16(0x8e14d2, short_tail ? 0xffff : 0);
        ram.write16(0x8e1464, static_cast<u16>((sample / 3) & 1u));
        ram.write32(0x8e1494, strip1 + 16);
        ram.write32(0x8e1490, strip2 + 16);
        ram.write32(0x90224c, sprites);
        ram.write8(0x91f798, static_cast<u8>(sample % 3 ? sample * 19u : 0u));
        ram.write16(0x91b720, static_cast<u16>(68 + sample));
        ram.write32(0x91b722, sample & 1u ? 0x40803050u : 0x84844280u);
        ram.write8(0x91b726, 0xc0);
        seed(0x91b6a0, 8 * 16, sample);
        seed(display - 16, 0x7100, sample);
        seed(sprites - 8, 0x10400, sample);
        seed(strip1 - 8, 0x2800, sample);
        seed(strip2 - 8, 0x2800, sample);
    }

    void gradient_inputs(u16 height, u16 road, bool tall, bool ground, u16 profile, unsigned sample) {
        ram.write16(0x8e141c, static_cast<u16>(1 + (sample / 2) % 4));
        ram.write16(0x8e1ecc, sample & 1u);
        ram.write16(0x8e142a, height);
        ram.write16(0x8e14da, road);
        ram.write16(0x8e1432, tall);
        ram.write16(0x8e143e, profile);
        ram.write32(0x8e1458, display);
        ram.write32(0x900f2c, sky_base);
        ram.write32(0x900f30, ground ? ground_base : 0);
        seed(sky_base, 256 * 4, 747 + sample);
        seed(ground_base, 256 * 4, 723 + sample);
        seed(display - 8, 0x8000, sample);
    }
};

void compare_cpu(const M68kState& expected, const M68kState& actual, u32 entry, unsigned sample) {
    if (expected.pc != actual.pc || expected.ccr() != actual.ccr()) {
        std::fprintf(stderr, "Entry %06x layout %u CCR %02x expected %02x\n",
                     entry, sample, actual.ccr(), expected.ccr());
        throw std::runtime_error("Display flags or continuation mismatch");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (actual.d[i] == expected.d[i] && actual.a[i] == expected.a[i]) continue;
        std::fprintf(stderr, "Entry %06x layout %u D/A%u %08x/%08x expected %08x/%08x\n",
                     entry, sample, i, actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
        throw std::runtime_error("Display scratch register mismatch");
    }
}

void compare_bytes(const Fixture& original, const Fixture& native, u32 address, u32 count, unsigned sample) {
    const auto* expected = original.ram.host_ptr(address);
    const auto* actual = native.ram.host_ptr(address);
    for (u32 i = 0; i < count; ++i) {
        if (expected[i] == actual[i]) continue;
        std::fprintf(stderr, "Display layout %u RAM %06x is %02x expected %02x\n",
                     sample, address + i, actual[i], expected[i]);
        throw std::runtime_error("Display scratch write mismatch");
    }
}

void run_pair(Fixture& original, Fixture& native, u32 entry, unsigned sample) {
    auto expected = original.initialize(entry, sample);
    auto actual = native.initialize(entry, sample);
    for (unsigned i = 0; i < 80000 && expected.pc != stop; ++i) original.runtime.step_block(expected);
    check(expected.pc == stop, "Original display workspace builder did not return");
    const auto result = run_native_frame(actual, [&](auto* frame) {
        return entry == XTR_DISPLAY_BUILD_SCRATCH ? xtr_display_build_scratch(frame, native.memory) :
                                                    xtr_display_fill_gradient(frame, native.memory);
    });
    const bool ok = !result.reason;
    check(ok, "C display workspace builder rejected a valid layout");
    actual.pc = native.runtime.pop32(actual);
    compare_cpu(expected, actual, entry, sample);
}

void verify_display(Fixture& original, Fixture& native) {
    unsigned sample = 0;
    for (const u16 total : {47, 95, 108, 109, 198, 225, 256})
        for (const bool tall : {false, true})
            for (const u16 profile : {0, 1, 0x8000})
                for (const bool compact : {false, true}) {
                    original.display_inputs(total, tall, profile, compact, sample);
                    native.display_inputs(total, tall, profile, compact, sample);
                    run_pair(original, native, XTR_DISPLAY_BUILD_SCRATCH, sample);
                    compare_bytes(original, native, display - 16, 0x7100, sample);
                    compare_bytes(original, native, sprites - 8, 0x10400, sample);
                    compare_bytes(original, native, strip1 - 8, 0x2800, sample);
                    compare_bytes(original, native, strip2 - 8, 0x2800, sample);
                    compare_bytes(original, native, 0x8e1450, 0x48, sample);
                    compare_bytes(original, native, 0x91b720, 16, sample++);
                }
    std::printf("%u original display workspace layouts matched\n", sample);
}

void verify_gradients(Fixture& original, Fixture& native) {
    unsigned sample = 0;
    for (const u16 height : {51, 94, 121})
        for (const bool tall : {false, true})
            for (const bool ground : {false, true})
                for (const u16 profile : {0, 1, 0x8000})
                    for (const u16 road : {u16{0}, u16{1}, u16(height / 2), u16(height - 1)}) {
                        original.gradient_inputs(height, road, tall, ground, profile, sample);
                        native.gradient_inputs(height, road, tall, ground, profile, sample);
                        run_pair(original, native, XTR_DISPLAY_FILL_GRADIENT, sample);
                        compare_bytes(original, native, display - 8, 0x8000, sample++);
                    }
    std::printf("%u original sky and ground gradient layouts matched\n", sample);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored Race.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify_display(original, native);
        verify_gradients(original, native);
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
