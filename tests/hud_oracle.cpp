#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "race_ui_step.h"
#include "race_hud.h"
#include "race_session.h"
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
        cpu.pc = XTR_UI_HUD;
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
    const XtrDisplayConfig display{.memory = native.memory};
    const auto fault = run_native_frame(actual, [&](auto* frame) { return xtr_race_ui_step(frame, &display, 0, false); });
    check(!fault.reason, "C HUD rejected a valid fixture");
    check(actual.pc == expected.pc && actual.ccr() == expected.ccr() && actual.a[4] == expected.a[4] &&
          actual.a[6] == expected.a[6] && actual.a[7] == expected.a[7] &&
          actual.d[6] == expected.d[6] && actual.d[7] == expected.d[7], "HUD caller handoff differs");
    const u32 view_bytes = (e.views + 1) * e.rows * 16u;
    for (const u32 pos : {first, second, text}) compare_bytes(original, native, e, pos - guard, view_bytes + guard * 2);
    compare_bytes(original, native, e, summary, 0x140);
    compare_bytes(original, native, e, 0x8e1400, 0x160);
    compare_bytes(original, native, e, car_base, 9 * car_size + 2);
}

void compare_cpu(const M68kState& a, const M68kState& b, const char* name) {
    if (a.pc != b.pc || a.ccr() != b.ccr()) {
        std::fprintf(stderr, "%s PC/CCR expected %06x/%02x, got %06x/%02x\n", name, a.pc, a.ccr(), b.pc, b.ccr());
        throw std::runtime_error("Race setup or summary condition code differs");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (a.d[i] == b.d[i] && a.a[i] == b.a[i]) continue;
        std::fprintf(stderr, "%s D/A%u expected %08x/%08x, got %08x/%08x\n", name, i, a.d[i], a.a[i], b.d[i], b.a[i]);
        throw std::runtime_error("Race setup or summary register differs");
    }
}

void verify_best_lap(Fixture& original, Fixture& native) {
    constexpr u32 bytes = 6 * 1600;
    unsigned count = 0;
    for (const u16 mode : {0, 1, 0x8000, 0xffff})
        for (const u16 ticks : {0, 1, 99, 100, 5999, 6000, 13337, 32767, 65535}) {
            const Example sample{bool(mode & 0x8000u), false, false, mode, ticks, 1, 1, 0, 68, count};
            for (auto* f : {&original, &native}) {
                f->ram.write16(0x8e1540, mode);
                f->ram.write16(0x8e1520, ticks);
                f->ram.write16(0x8e150a, 0xcc55);
                f->ram.write32(0x8e146e, 0xccaa55aa);
                f->ram.write32(0x901f38, summary + 7);
                for (u32 i = 0; i < bytes; ++i)
                    f->ram.write8(summary + i, static_cast<u8>(i * 13 + count * 5));
            }
            auto a = original.initialize_cpu(count);
            auto b = native.initialize_cpu(count);
            a.pc = b.pc = XTR_UI_BEST_LAP;
            for (unsigned i = 0; i < 2400 && a.pc != stop; ++i) original.runtime.step_block(a);
            check(a.pc == stop, "Original best lap did not return");
            const XtrDisplayConfig display{.memory = native.memory};
            const auto fault = run_native_frame(b, [&](auto* frame) { return xtr_race_ui_step(frame, &display, 0, false); });
            check(!fault.reason, "Best lap rejected a valid strip");
            compare_cpu(a, b, "Best lap");
            compare_bytes(original, native, sample, summary, bytes);
            compare_bytes(original, native, sample, 0x8e146e, 5);
            compare_bytes(original, native, sample, 0x8e150a, 2);
            ++count;
        }
    std::printf("%u best-lap strips matched, including arena placeholders\n", count);
}

void verify_cold_setup(Fixture& original, Fixture& native) {
    constexpr u32 exec = 0x86a000;
    const auto fill = [](Fixture& f, u32 address, u32 size, unsigned seed) {
        for (u32 i = 0; i < size; ++i) f.ram.write8(address + i, static_cast<u8>(0x55 + i * 19 + seed));
    };
    unsigned count = 0;
    constexpr u16 ownership[] = {0, 1, 0x8000, 0x7fff, 0xffff, 1};
    for (const u32 free : {0u, 0x2edffu, 0x2ee00u, 0x2ee01u, 0x158212u, 0xff321232u}) {
        for (auto* f : {&original, &native}) {
            f->ram.write32(4, exec);
            f->ram.write16(0, static_cast<u16>(0xbc21u + count));
            for (const auto [address, size] : {std::pair{0x8df35cu, 0x388u}, {0x8df6e8u, 0x394u},
                      {0x8e1400u, 0xbecu}, {0x90cee0u, 8u}, {0x912c2au, 8u}, {0x900f34u, 96u}})
                fill(*f, address, size, count);
        }
        auto a = original.initialize_cpu(count);
        auto b = native.initialize_cpu(count);
        a.pc = b.pc = XTR_RACE_DEFAULTS;
        for (unsigned i = 0; i < 1900 && a.pc != stop; ++i) original.runtime.step_block(a);
        check(a.pc == stop, "Original Race defaults did not return");
        run_native_frame(b, [&](auto* frame) { xtr_race_session_defaults(frame, native.memory); return true; });
        b.pc = native.runtime.pop32(b);
        compare_cpu(a, b, "Race defaults");
        const Example sample{false, false, false, 0, 0, 1, 8, 0, 68, count};
        for (const auto [address, size] : {std::pair{0x8e1400u, 0xbecu}, {0x8df6e8u, 0x394u},
                  {0x90cee0u, 8u}, {0x912c2au, 8u}, {0x90fb20u, 4u}, {0x90d72eu, 2u}, {0x90fa18u, 2u}})
            compare_bytes(original, native, sample, address, size);

        a = original.initialize_cpu(count);
        b = native.initialize_cpu(count);
        a.pc = b.pc = XTR_RACE_ART_SETUP;
        std::vector<u32> old_calls;
        for (auto* f : {&original, &native}) {
            f->ram.write16(0x8dce9a, ownership[count]);
            fill(*f, 0x8dd8d6, 18, count);
        }
        const auto query = [free](M68kState& cpu, u32 call, std::vector<u32>& seen) {
            check(call == exec - 0xd8 && cpu.a[6] == exec && cpu.d[1] == 0x20004,
                  "Wrong fast-memory query");
            seen.push_back(call);
            cpu.d[0] = free;
            sem::logic_flags32(cpu, free);
        };
        for (unsigned i = 0; i < 512 && a.pc != stop; ++i) {
            if (a.pc == 0x8dda60 || a.pc == 0x8ddb00) old_calls.push_back(a.pc);
            // Bypass only the hardware transaction in the former SDL build.
            // The original instructions still own the test, write and return.
            if (a.pc == 0x8dda80) a.pc = 0x8ddafa;
            else if (a.pc == 0x8ddb16) a.pc = 0x8ddbda;
            else if (a.pc == exec - 0xd8) {
                query(a, a.pc, old_calls);
                a.pc = original.runtime.pop32(a);
            } else original.runtime.step_block(a);
        }
        check(a.pc == stop, "Original Race art setup did not return");
        struct QueryProbe {
            Fixture& fixture;
            u32 available, exec;
            u16 ownership;
            unsigned calls;
        } probe{native, free, exec, ownership[count], 0};
        run_native_frame(b, [&](auto* frame) {
            xtr_race_session_bind_art(frame, native.memory, [](void* opaque, XtrCallbackState* f, u32 pc) {
                auto& p = *static_cast<QueryProbe*>(opaque);
                check(pc == p.exec - 0xd8 && f->a[6] == p.exec && f->d[1] == 0x20004,
                      "C queried the wrong memory pool");
                check(p.fixture.runtime.read16(0x8dce9a) == (p.ownership & 0x8000u ? p.ownership : 0) &&
                      p.fixture.runtime.read16(0x8e144c) == 0, "C queried before releasing display ownership");
                f->d[0] = p.available;
                xtr_callback_test(f, 32, p.available);
                ++p.calls;
            }, &probe);
            return true;
        });
        b.pc = native.runtime.pop32(b);
        check(old_calls == std::vector<u32>{0x8dda60, 0x8ddb00, 0x8dda60, exec - 0xd8, 0x8ddb00} &&
              probe.calls == 1, "Race art service order differs");
        compare_cpu(a, b, "Race art");
        for (const auto [address, size] : {std::pair{0x8e1400u, 0x2dau}, {0x900f34u, 96u}, {0x905370u, 40u},
                  {0x8dce9au, 2u}, {0x8dd8d6u, 18u}})
            compare_bytes(original, native, sample, address, size);
        ++count;
    }
    std::printf("%u cold defaults and art setups matched, including the memory profile boundary\n", count);
}

void verify_status_art(Fixture& original, Fixture& native) {
    constexpr u32 art = 0x20000, buffer = 0x28000;
    unsigned cases = 0;
    for (u16 cars = 1; cars <= 8; ++cars)
        for (unsigned order = 0; order < 8; ++order) {
            for (auto* f : {&original, &native}) {
                f->ram.write32(0xf1b8, art);
                f->ram.write16(0x8e1422, cars);
                for (unsigned i = 0; i < cars; ++i)
                    f->ram.write16(car_base + car_size * i + 0x30, static_cast<u16>((order + i * 3) & 7));
                for (unsigned i = 0; i < XTR_STATUS_ART_BYTES; ++i)
                    f->ram.write8(art + i, static_cast<u8>(i * 37u + (i >> 7) + cases));
            }
            auto a = original.initialize_cpu(cases);
            a.pc = 0x919d54;
            for (unsigned i = 0; i < 24000 && a.pc != 0x919e60; ++i) {
                if (a.pc == 0x8ddd7e) {
                    check(a.d[2] == XTR_STATUS_ART_BYTES + 2, "Original HUD allocation size differs");
                    a.d[0] = buffer;
                    a.pc = original.runtime.pop32(a);
                } else original.runtime.step_block(a);
            }
            check(a.pc == 0x919e60, "Original status art did not reach release");
            XtrStatusArt staged{};
            check(xtr_stage_race_status_art(native.memory, buffer, &staged), "C status art rejected roster");
            check(staged.best == a.a[0] && a.a[1] == XTR_STATUS_BLANK &&
                  staged.last_source == a.a[2] && staged.last_destination == a.a[3] &&
                  staged.next_car == a.a[4] && staged.last_column == a.d[1] &&
                  (staged.blank_columns ? 0xffff : 0) == static_cast<u16>(a.d[7]),
                  "Status art registers differ before release");
            const Example sample{true, false, false, 0, 0, 1, cars, 0, 68, order};
            compare_bytes(original, native, sample, 0x901f30, 12);
            compare_bytes(original, native, sample, art, XTR_STATUS_ART_BYTES);
            compare_bytes(original, native, sample, buffer, XTR_STATUS_ART_BYTES);
            ++cases;
        }
    std::printf("%u status art layouts matched before release\n", cases);
}

void verify_decimal(Fixture& original, Fixture& native) {
    constexpr u32 digits = 0x38500;
    unsigned cases = 0;
    for (unsigned sample = 0; sample <= 257; ++sample) {
        // Sample across the 16-bit range, including zero and 65535, with
        // adjacent byte guards and nonzero high bits in the source register.
        const auto value = static_cast<u16>(sample * 255u);
        for (auto* f : {&original, &native})
            for (u32 i = 0; i < 7; ++i) f->ram.write8(digits - 1 + i, 0xbc);
        auto cpu = original.initialize_cpu(sample);
        cpu.pc = 0x8ddbe6;
        cpu.a[0] = digits;
        cpu.d[0] = 0x90a70000u | value;
        for (unsigned i = 0; cpu.pc != stop && i < 128; ++i) original.runtime.step_block(cpu);
        check(cpu.pc == stop && cpu.a[0] == digits + 5, "Original decimal formatter did not return");
        xtr_write_race_decimal5(native.ram.host_ptr(digits), value);
        const Example e{false, false, false, 0, 0, 1, 8, 0, 68, sample};
        compare_bytes(original, native, e, digits - 1, 7);
        ++cases;
    }
    std::printf("%u five-digit race captions matched\n", cases);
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
        verify_best_lap(original, native);
        verify_cold_setup(original, native);
        verify_status_art(original, native);
        verify_decimal(original, native);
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
