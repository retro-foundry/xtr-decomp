#include "blocks.hpp"
#include "program_image.hpp"
#include "race_hud_abi.hpp"
#include "amiga_recomp/fragment_68020.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stack = 0x15000, stop = 0x17100, summary = 0x18000;
constexpr u32 first = 0x20000, second = 0x28000, text = 0x30000, guard = 32;
constexpr u32 car_base = 0x8e16da, car_size = 0xe2, extra = 0x8e1dea;

void check(bool ok, const char* error) {
    if (!ok) throw std::runtime_error(error);
}

struct Example {
    bool arena, redraw, extra_view;
    u16 display, phase, views, cars, start, rows;
    unsigned pattern;

    void describe() const {
        std::fprintf(stderr, "HUD arena %u redraw %u extra %u mode %04x phase %04x "
                     "views %u cars %u first %u rows %u pattern %u\n",
                     arena, redraw, extra_view, display, phase, views, cars, start, rows, pattern);
    }
};

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrEffectMemory memory{&ram, [](void* opaque, u32 address, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(opaque);
        auto* start = ram.host_ptr(address);
        check(start && ram.host_ptr(address + size - 1) == start + size - 1, "Noncontiguous HUD fixture");
        return start;
    }, 0, 0, 0};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
    }

    M68kState initialize_cpu(unsigned seed) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x2266fe32 + 326911u * i + 1623u * seed;
            cpu.a[i] = 0x692320 + 33137u * i;
        }
        cpu.a[7] = stack;
        cpu.pc = xtr::race_hud_entry;
        cpu.set_ccr(static_cast<u8>(seed & 31));
        runtime.push32(cpu, stop);
        return cpu;
    }

    void setup(const Example& e) {
        ram.write16(0x8e1416, e.start ? 1 : 0);
        ram.write16(0x8e1418, e.start);
        ram.write16(0x8e141c, e.views);
        ram.write16(0x8e1422, e.cars);
        ram.write16(0x8e142c, e.rows);
        ram.write16(0x8e143c, e.display);
        ram.write16(0x8e1476, e.redraw);
        ram.write8(0x8e14b9, e.pattern & 1u ? 2 : 0);
        ram.write16(0x90ecc4, e.phase);
        ram.write16(0x8e1540, e.arena ? 0xffff : 0);
        ram.write16(0x8e1522, 5);
        ram.write16(0x8e1ecc, e.extra_view);
        ram.write32(0x8e1494, first);
        ram.write32(0x8e1490, second);
        ram.write32(0x8e148c, text);
        ram.write32(0x901f34, summary);
        ram.write32(0x8e146e, 0x4a6258f2);
        ram.write16(0x8e1472, 0xa53c);
        ram.write16(0x8e150a, 0x9123);

        const u32 view_bytes = (e.views + 1) * e.rows * 16u;
        for (const u32 pos : {first, second, text}) {
            auto* bytes = ram.host_ptr(pos - guard);
            for (u32 i = 0; i < view_bytes + guard * 2; ++i)
                bytes[i] = static_cast<u8>(i * 19 + (i >> 8) * 29 + (pos >> 13) + e.pattern);
        }
        for (u32 i = 0; i < 0x140; ++i) ram.write8(summary + i, static_cast<u8>(i * 33 + 91 + e.pattern));

        for (unsigned i = 0; i < 9; ++i) {
            const u32 car = i == 8 ? extra : car_base + car_size * i;
            const unsigned p = (e.pattern + i * 7) % 12u;
            constexpr u16 times[] = {0xffff, 0, 6000, 2699, 360, 350, 12345, 6400, 6500, 0x8000, 299, 6001};
            constexpr u16 items[] = {0, 1, 14, 20, 0xfffb, 0xffec, 0xffff, 13, 0, 18, 14, 4};
            ram.write16(car + 0x32, static_cast<u16>(i % e.cars));
            ram.write16(car + 0x9a, times[p]);
            ram.write16(car + 0x9c, times[(p + 5) % 12]);
            ram.write16(car + 0x9e, p % 4 ? times[p] : times[(p + 5) % 12]);
            ram.write16(car + 0xa2, static_cast<u16>(p + (i == 8 ? p % 3 : 1)));
            ram.write16(car + 0xa4, (i + p) % 4 ? 3 : ram.peek16(car + 0xa2));
            ram.write16(car + 0xaa, static_cast<u16>((i + p) % (e.cars + 1)));
            ram.write16(car + 0xac, p % 6 ? 1 : ram.peek16(car + 0xaa));
            ram.write16(car + 0x2c, items[p]);
            ram.write16(car + 0x2e, p % 4 ? items[(p + 3) % 12] : items[p]);
            ram.write16(car + 0x20, e.pattern % 3 ? 21 : 2);
            ram.write16(car + 0xb2, p % 7 || !e.pattern ? 0 : 0xffff);
            for (unsigned j = 0; j < 8; ++j) {
                const u8 score = static_cast<u8>((i + p) % 4 ? j * (7 + p) + p : p);
                ram.write8(car + 0xd0 + j, score);
                ram.write8(car + 0xd8 + j, p % 3 ? (128u + 9u * j) : score);
            }
            if (p == 9) ram.write8(car + 0xd8, ram.peek8(car + 0xd7));
            ram.write16(car + 0xe0, e.pattern % 2 ? static_cast<u16>(0u - 19u * p) : static_cast<u16>(22u * p));
        }
    }
};

void compare_bytes(const Fixture& original, const Fixture& native, const Example& e, u32 start, u32 count) {
    const auto* expected = original.ram.host_ptr(start);
    const auto* actual = native.ram.host_ptr(start);
    for (u32 i = 0; i < count; ++i) {
        if (expected[i] == actual[i]) continue;
        e.describe();
        std::fprintf(stderr, "HUD RAM %06x value %02x expected %02x\n", start + i, actual[i], expected[i]);
        throw std::runtime_error("Race HUD writes differ");
    }
}

void compare(Fixture& original, Fixture& native, const Example& e, unsigned seed) {
    auto expected = original.initialize_cpu(seed);
    auto actual = native.initialize_cpu(seed);
    for (unsigned i = 0; i < 16000 && expected.pc != stop; ++i) original.runtime.step_block(expected);
    check(expected.pc == stop, "Original HUD did not return");
    check(xtr::update_race_hud(actual, native.memory), "C HUD rejected a valid fixture");
    actual.pc = native.runtime.pop32(actual);
    check(actual.pc == expected.pc && actual.ccr() == expected.ccr() && actual.a[4] == expected.a[4] &&
          actual.a[6] == expected.a[6] && actual.a[7] == expected.a[7] &&
          actual.d[6] == expected.d[6] && actual.d[7] == expected.d[7], "HUD caller handoff differs");
    const u32 view_bytes = (e.views + 1) * e.rows * 16u;
    for (const u32 pos : {first, second, text}) compare_bytes(original, native, e, pos - guard, view_bytes + guard * 2);
    compare_bytes(original, native, e, summary, 0x140);
    compare_bytes(original, native, e, 0x8e1400, 0x160);
    compare_bytes(original, native, e, car_base, 9 * car_size + 2);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored Race.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        unsigned fields = 0, overlays = 0, links = 0;
        for (const bool arena : {false, true})
            for (const u16 mode : {0xffff, 0, 1})
                for (const bool extra_view : {false, true})
                    for (const bool redraw : {false, true})
                        for (unsigned p = 0; p < 12; ++p) {
                            const u16 cars = static_cast<u16>(1 + p % 8);
                            const bool linked = p % 3 == 1 && cars > 1 && (cars < 8 || !extra_view);
                            const u16 local = linked ? 1 : static_cast<u16>(p % 2 ? cars : 1);
                            constexpr std::array<u16, 3> rows{68, 126, 192};
                            const Example e{arena, redraw, extra_view, mode, static_cast<u16>(p % 3 ? -3 : 1),
                                            local, cars, static_cast<u16>(linked ? cars - 1 : 0), rows[p % 3], p};
                            original.setup(e);
                            native.setup(e);
                            compare(original, native, e, fields++);
                            compare(original, native, e, fields++); // Reuse live dirty and prior-field caches.
                            links += 2 * linked;
                            overlays += 2 * extra_view;
                        }
        std::printf("%u ranked and arena HUD fields matched (%u extra-view and %u offset-roster fields)\n",
                    fields, overlays, links);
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
