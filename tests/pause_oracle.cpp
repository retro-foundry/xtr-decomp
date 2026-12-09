#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "race_ui_step.h"
#include "amiga_recomp/fragment_68020.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stack = 0x15000, stop = 0x17100;
constexpr u32 edge = 0x912c16, delay = 0x912c18, cooldown = 0x912c14, queued = 0x912c1a, last = 0x912c1c;
constexpr u32 state = 0x8e151c, previous = 0x8e151e, raw = 0x8dd8d6;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class PausePorts : public MmioDevice {
public:
    u16 joystick{};
    bool fire{};
    u16 read16(u32 address) override {
        check(address == 0xdff00c, "Unexpected original joystick read");
        return joystick;
    }
    u8 read8(u32 address) override {
        check(address == 0xbfe001, "Unexpected original fire read");
        return fire ? 0x7f : 0xff;
    }
    void write8(u32, u8) override { throw std::runtime_error("Unexpected original pause byte write"); }
    void write16(u32, u16) override { throw std::runtime_error("Unexpected original pause word write"); }
};

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    PausePorts ports;
    const XtrEffectMemory memory{&ram, [](void* opaque, u32 address, u32 bytes) {
        auto& ram = *static_cast<GuestMemory*>(opaque);
        auto* start = ram.host_ptr(address);
        check(start && start + bytes - 1 == ram.host_ptr(address + bytes - 1), "Noncontiguous pause fixture");
        return start;
    }, 0, 0, 0};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) {
            ram.map_device(0xdff000, 0x1000, &ports, RegionKind::Custom);
            ram.map_device(0xbfe000, 0x1000, &ports, RegionKind::Cia);
            generated::install_blocks(runtime.blocks());
        }
    }

    M68kState caller(u32 entry, unsigned sample) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x123a7cd1u + 174823u * i + 98991u * sample;
            cpu.a[i] = 0x87606bu + 8843u * i;
        }
        cpu.a[6] = 0xdff000;
        cpu.a[7] = stack;
        cpu.pc = entry;
        cpu.set_ccr(static_cast<u8>(sample & 31u));
        runtime.push32(cpu, stop);
        return cpu;
    }

    void prime(u16 phase, u16 wait, u16 pending, u8 key, u8 held) {
        ram.write16(state, phase);
        ram.write16(cooldown, wait);
        ram.write16(edge, 0x1234);
        ram.write16(delay, 6);
        ram.write16(queued, pending);
        ram.write8(raw, key);
        ram.write8(last, held);
    }

    template<typename End>
    void run(M68kState& cpu, End end) {
        for (unsigned i = 0; i < 512 && !end(cpu.pc); ++i) runtime.step_block(cpu);
        check(end(cpu.pc), "Original pause action did not reach the expected boundary");
    }
};

void bytes_match(const Fixture& original, const Fixture& native, u32 start, u32 count) {
    for (u32 i = 0; i < count; ++i) {
        if (original.ram.peek8(start + i) == native.ram.peek8(start + i)) continue;
        std::fprintf(stderr, "Pause RAM %06x is %02x, expected %02x\n", start + i,
                     native.ram.peek8(start + i), original.ram.peek8(start + i));
        throw std::runtime_error("Pause RAM mismatch");
    }
}

void registers_match(const M68kState& original, const M68kState& native) {
    check(original.pc == native.pc && original.ccr() == native.ccr(), "Pause CPU flags or continuation mismatch");
    for (unsigned i = 0; i < 8; ++i)
        check(original.d[i] == native.d[i] && original.a[i] == native.a[i], "Pause scratch register mismatch");
}

void run_ui(Fixture& fixture, M68kState& cpu, u16 joystick = 0, bool fire = false) {
    const XtrDisplayConfig display{.memory = fixture.memory};
    const auto fault = run_native_frame(cpu, [&](auto* frame) { return xtr_race_ui_step(frame, &display, joystick, fire); });
    check(!fault.reason, "Native race UI rejected an authored state");
}

void verify_input(Fixture& original, Fixture& native) {
    for (unsigned i = 0; i < 1024; ++i) {
        const u16 bits = static_cast<u16>(i);
        original.ports.joystick = bits;
        auto expected = original.caller(XTR_UI_PAUSE_STICK, i);
        auto actual = native.caller(XTR_UI_PAUSE_STICK, i);
        original.run(expected, [](u32 pc) { return pc == stop; });
        run_ui(native, actual, bits);
        registers_match(expected, actual);
    }

    constexpr std::array<u8, 7> scan_keys{0, 0x45, 0x4e, 0x4c, 0x53, 0x5f, 0x4a};
    constexpr std::array<u8, 9> held_keys{0, 0x44, 0x45, 0x4c, 0x4d, 0x4e, 0x4f, 0x53, 0x5f};
    constexpr std::array<u16, 8> directions{0, 0x100, 1, 0x200, 2, 0x102, 0x300, 0x201};
    unsigned sample = 0, routed = 0, edges = 0;
    for (const u16 paused : {0, 1})
        for (const bool fire : {false, true})
            for (const auto joystick : directions)
                for (const u16 wait : {0, 4, 5, 0xffff})
                    for (unsigned i = 0; i < scan_keys.size() * 3; ++i) {
                        const auto key = scan_keys[i % scan_keys.size()];
                        const auto held = held_keys[(i + sample / 16) % held_keys.size()];
                        const u16 pending = i / scan_keys.size() == 0 ? 0 : i / scan_keys.size() == 1 ? 0x45 : 0x4d;
                        original.prime(paused, wait, pending, key, held);
                        native.prime(paused, wait, pending, key, held);
                        original.ports.joystick = joystick;
                        original.ports.fire = fire;
                        auto expected = original.caller(XTR_UI_READ_KEY, sample);
                        auto actual = native.caller(XTR_UI_READ_KEY, sample);
                        original.run(expected, [](u32 pc) {
                            return pc == stop || (pc >= 0x911e86 && pc < 0x918000) || (pc < 0x911dcc && pc != 0x8ddd3c &&
                                !(pc > 0x8ddd3c && pc < 0x8ddd7e));
                        });
                        run_ui(native, actual, joystick, fire);
                        if (expected.ccr() != actual.ccr() || expected.pc != actual.pc)
                            std::fprintf(stderr, "Sample %u pause %u joy %04x fire %u pending %04x key %02x last %02x: "
                                                "target=%06x flags=%02x expected=%06x flags=%02x\n",
                                         sample, paused, joystick, fire, pending, key, held,
                                         actual.pc, actual.ccr(), expected.pc, expected.ccr());
                        registers_match(expected, actual);
                        bytes_match(original, native, cooldown, 10);
                        ++sample;
                        routed += actual.pc != stop;
                        edges += native.ram.peek16(edge) != 0;
                    }
    check(routed && edges, "No original pause routes or key edges exercised");
    std::printf("1024 joystick words and %u key polls matched (%u routed, %u key edges)\n", sample, routed, edges);
}

void verify_transitions(Fixture& original, Fixture& native) {
    unsigned toggles = 0, pages = 0, exits = 0;
    for (const u16 press : {0, 1, 0x8000})
        for (const u16 phase : {0, 1, 2})
            for (const u16 saved : {0, 1, 2}) {
                for (Fixture* f : {&original, &native}) {
                    f->ram.write16(edge, press);
                    f->ram.write16(state, phase);
                    f->ram.write16(previous, saved);
                    f->ram.write16(0x91bf50, 0xc26f);
                    f->ram.write16(0x91b30a, 0);
                    f->ram.write32(0x8dce92, 0x12000);
                    f->ram.write32(0x8e146a, 0xad614);
                }
                auto expected = original.caller(XTR_PAUSE_TOGGLE, toggles);
                original.run(expected, [](u32 pc) { return pc == stop || pc == XTR_UI_PAUSE_OPEN || pc == 0x911f8e; });
                // Continue only the RAM save on standalone resume. Original hardware writes are outside this boundary.
                if (expected.pc == 0x911f8e) {
                    expected.pc = 0x911f94;
                    original.run(expected, [](u32 pc) { return pc == 0x911f9e; });
                }
                auto actual = native.caller(XTR_PAUSE_TOGGLE, toggles);
                run_ui(native, actual);
                const u32 boundary = expected.pc == 0x911f9e ? u32{XTR_UI_PAUSE_COLORS} : expected.pc;
                check(actual.pc == boundary && (actual.pc == stop || static_cast<u16>(actual.d[0]) == saved),
                      "Pause toggle selected a different transition");
                bytes_match(original, native, state, 4);
                bytes_match(original, native, 0x91bf50, 2);
                bytes_match(original, native, 0x8e146a, 4);
                ++toggles;
            }
    for (const u16 press : {0, 1})
        for (const u32 direction : {XTR_PAUSE_PREVIOUS, XTR_PAUSE_NEXT})
            for (unsigned page = 0; page < 8; ++page) {
                for (Fixture* f : {&original, &native}) {
                    f->ram.write16(edge, press);
                    f->ram.write16(XTR_PAUSE_PAGE, static_cast<u16>(page));
                    f->ram.write32(XTR_PAUSE_TEXT, 0x8d33f0);
                    for (unsigned button = 0; button < 3; ++button)
                        f->ram.write32(XTR_PAUSE_LEFT + button * 4, 0x987e00 + 16 * button);
                }
                auto expected = original.caller(direction, pages);
                original.run(expected, [](u32 pc) { return pc == stop || pc == 0x912868 || pc == 0x912908; });
                auto actual = native.caller(direction, pages);
                run_ui(native, actual);
                check(actual.pc == stop, "Pause page switch did not resume the field");
                bytes_match(original, native, XTR_PAUSE_PAGE, 6);
                bytes_match(original, native, XTR_PAUSE_LEFT, 12);
                ++pages;
            }
    for (const u16 press : {0, 1, 0x8000}) {
        for (Fixture* f : {&original, &native}) {
            f->ram.write16(edge, press);
            f->ram.write16(0x8e1506, 0x8aab);
        }
        auto expected = original.caller(XTR_PAUSE_EXIT, exits);
        original.run(expected, [](u32 pc) { return pc == stop; });
        auto actual = native.caller(XTR_PAUSE_EXIT, exits);
        run_ui(native, actual);
        check(actual.pc == stop && actual.z == !press, "Incorrect debounced exit request");
        bytes_match(original, native, 0x8e1506, 2);
        ++exits;
    }
    for (Fixture* f : {&original, &native}) {
        f->ram.write32(0x8e1450, 0x12000);
        f->ram.write16(0x91f574, 0x12ab);
        f->ram.write16(0x91f578, 0x54cd);
        f->ram.write16(0x91f57c, 0x79ef);
    }
    auto opening = original.caller(XTR_UI_PAUSE_OPEN, 0);
    original.run(opening, [](u32 pc) { return pc == 0x91d522; });
    auto active = native.caller(XTR_UI_PAUSE_OPEN, 0);
    run_ui(native, active);
    check(active.pc == stop, "Pause open did not resume the field");
    bytes_match(original, native, XTR_PAUSE_PAGE, 6);
    bytes_match(original, native, XTR_PAUSE_LEFT, 12);
    bytes_match(original, native, XTR_PAUSE_ROW, 2);
    bytes_match(original, native, 0x90cef0, 6);
    bytes_match(original, native, delay, 2);
    auto restoring = original.caller(XTR_UI_PAUSE_COLORS, 0);
    original.run(restoring, [](u32 pc) { return pc == XTR_UI_PAUSE_REFRESH; });
    auto colors = native.caller(XTR_UI_PAUSE_COLORS, 0);
    run_ui(native, colors);
    registers_match(restoring, colors);
    bytes_match(original, native, 0x91f574, 10);
    std::printf("%u pause transitions, %u page switches, %u exit checks and the palette round trip matched\n",
                toggles, pages, exits);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored Race.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify_input(original, native);
        verify_transitions(original, native);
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
