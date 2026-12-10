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
constexpr u32 stack = 0x15000, stop = 0x17100, keys = 0x8dd8d8;
constexpr u32 keys_to_controls = 0x912e14, out = 0x912c26, command = 0x912c1a;
constexpr u32 axes = 0x912c34, buttons = 0x912ce4, modes = 0x912c2e;

void check(bool condition, const char* problem) {
    if (!condition) throw std::runtime_error(problem);
}

class TestControllerBus : public MmioDevice {
public:
    XtrControlSignals signals{};
    std::array<unsigned, 2> clocks{};
    int serial_socket = -1;
    u8 direction{};

    u8 read8(u32 address) override {
        switch (address) {
        case 0xbfe001: return static_cast<u8>(0xffu ^ (signals.fire[0] ? 64u : 0u) ^ (signals.fire[1] ? 128u : 0u));
        case 0xbfe201: return direction;
        case 0xbfe101: return signals.parallel_lines;
        case 0xbfd000: return static_cast<u8>(0xffu ^ (signals.parallel_fire[0] ? 4u : 0u) ^ (signals.parallel_fire[1] ? 1u : 0u));
        case 0xdff016: return static_cast<u8>(signals.pot_lines >> 8);
        default: throw std::runtime_error("Unexpected original controller byte read");
        }
    }

    u16 read16(u32 address) override {
        switch (address) {
        case 0xdff00a: return signals.joystick[0];
        case 0xdff00c: return signals.joystick[1];
        case 0xdff016: {
            check(serial_socket >= 0, "Original requested an unselected serial pad");
            const unsigned socket = static_cast<unsigned>(serial_socket);
            const unsigned index = clocks[socket]++;
            check(index < 8, "Original serial pad overran its eight data bits");
            const bool pressed = (signals.serial_pad[socket] & (0x80u >> index)) != 0;
            const u16 wire = socket ? 0x4000 : 0x0400;
            return pressed ? static_cast<u16>(signals.pot_lines & ~wire) : static_cast<u16>(signals.pot_lines | wire);
        }
        default: throw std::runtime_error("Unexpected original controller word read");
        }
    }

    void write8(u32 address, u8 value) override {
        if (address == 0xbfe201) direction = value;
        else check(address == 0xbfe001, "Unexpected original controller byte write");
    }

    void write16(u32 address, u16 value) override {
        check(address == 0xdff034, "Unexpected original controller word write");
        if (value == 0xf600) serial_socket = 0;
        else if (value == 0x6f00) serial_socket = 1;
        else if (value == 0xffff) serial_socket = -1;
        else throw std::runtime_error("Unexpected original pad selector");
    }
};

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    TestControllerBus bus;
    const XtrEffectMemory memory{&ram, [](void* opaque, u32 where, u32 bytes) {
        auto& ram = *static_cast<GuestMemory*>(opaque);
        auto* begin = ram.host_ptr(where);
        check(begin && ram.host_ptr(where + bytes - 1) == begin + bytes - 1, "Noncontiguous controls fixture");
        return begin;
    }, 0, 0, 0};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) {
            ram.map_device(0xdff000, 0x1000, &bus, RegionKind::Custom);
            ram.map_device(0xbfd000, 0x2000, &bus, RegionKind::Cia);
            generated::install_blocks(runtime.blocks());
        }
        for (unsigned raw = 0; raw < 256; ++raw)
            ram.write32(keys_to_controls + 4 * raw, (1u << (raw % 16)) | (1u << ((raw * 7) % 32)));
        for (unsigned socket = 0; socket < 4; ++socket) {
            for (unsigned index = 0; index < 11; ++index)
                ram.write32(axes + socket * 0x2c + 4u * index, (index << (8 * socket)) | (index & 1u ? 1u << ((socket + 2) * 8 % 32 + 4) : 0u));
            for (unsigned i = 0; i < 6; ++i)
                ram.write32(buttons + socket * 0x18 + 4u * i, 1u << ((socket * 8 + i + 4) % 32));
        }
    }

    M68kState initialize(unsigned sample, unsigned variation, u16 first, u16 second, bool adapter) {
        for (unsigned i = 0; i < 6; ++i)
            ram.write8(keys + i, variation == 0 || (i + sample) % 5 == 0 ? 0 : static_cast<u8>(sample * 17 + 51 * i));
        ram.write16(modes, first);
        ram.write16(modes + 2, second);
        ram.write16(modes + 4, adapter ? 0xffff : 0);
        ram.write16(command, 0x6b);
        ram.write32(out + 4, variation == 0 ? 0 : (1u << (sample % 32)));

        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x67366438u + 0x321147u * i + 3243u * sample;
            cpu.a[i] = 0xa87100u + 0x2872u * i;
        }
        cpu.a[6] = 0xdff000;
        cpu.a[7] = stack;
        cpu.pc = XTR_MATCH_READ_CONTROLLERS;
        cpu.set_ccr(static_cast<u8>(sample & 31u));
        runtime.push32(cpu, stop);
        return cpu;
    }

    void run_original(M68kState& cpu, const XtrControlSignals& signals) {
        bus.signals = signals;
        bus.clocks = {};
        bus.serial_socket = -1;
        bus.direction = 0;
        for (unsigned i = 0; i < 2048 && cpu.pc != stop; ++i) runtime.step_block(cpu);
        check(cpu.pc == stop && bus.serial_socket == -1, "Original controller sample did not return its ports to neutral");
    }
};

void run_cases(Fixture& original, Fixture& native) {
    constexpr u16 joy_input[] = {0, 1, 0x100, 0x300, 0x101, 0x201, 0x102, 0x203, 0xf9f3, 0x8080, 0xffff};
    unsigned sample = 0, serial = 0, parallel = 0, pause = 0, empty = 0;
    for (const u16 first : {0xffff, 0, 1})
        for (const u16 second : {0xffff, 0, 2})
            for (const bool adapter : {false, true})
                for (unsigned variation = 0; variation < 32; ++variation) {
                    auto expected = original.initialize(sample, variation, first, second, adapter);
                    auto actual = native.initialize(sample, variation, first, second, adapter);
                    const XtrControlSignals signals{
                        .joystick = {joy_input[(variation * 3) % std::size(joy_input)], joy_input[variation % std::size(joy_input)]},
                        .fire = {bool(variation & 1), bool(variation & 2)},
                        .serial_pad = {static_cast<u8>(variation * 53), static_cast<u8>(variation * 91)},
                        .pot_lines = static_cast<u16>(0xffffu ^ (variation & 4 ? 0x0400u : 0u) ^ (variation & 8 ? 0x4000u : 0u)),
                        .parallel_lines = static_cast<u8>(0xffu ^ (variation * 19u)),
                        .parallel_fire = {bool(variation & 4), bool(variation & 0x10)},
                    };
                    original.run_original(expected, signals);
                    auto frame = to_native_frame(actual);
                    xtr_match_read_inputs(&frame, native.memory, &signals);
                    from_native_frame(actual, frame);
                    check(actual.pc == expected.pc && actual.ccr() == expected.ccr(), "Controller sampler flags or continuation mismatch");
                    for (unsigned i = 0; i < 8; ++i) {
                        if (expected.d[i] == actual.d[i] && expected.a[i] == actual.a[i]) continue;
                        std::fprintf(stderr, "Controller sample %u register %u D/A %08x/%08x expected %08x/%08x\n",
                                     sample, i, actual.d[i], actual.a[i], expected.d[i], expected.a[i]);
                        throw std::runtime_error("Controller sampler scratch register mismatch");
                    }
                    check(original.ram.read32(out) == native.ram.read32(out) &&
                          original.ram.read16(command) == native.ram.read16(command), "Controller sample or pause latch differs");
                    check(original.bus.clocks[0] == (first == 1 ? 8u : 0u) && original.bus.clocks[1] == (second == 2 ? 8u : 0u),
                          "Controller fixture did not exercise selected serial pad arms");
                    serial += first == 1 || second == 2;
                    parallel += adapter;
                    pause += original.ram.read16(command) == 0x45;
                    empty += !original.ram.read32(out);
                    ++sample;
                }
    check(serial && parallel && pause && empty, "Controller fixtures missed a binding type or neutral sample");
    std::printf("%u race controller samples matched (%u serial-pad, %u parallel, %u pause, %u neutral)\n",
                sample, serial, parallel, pause, empty);
}
void check_sdl_keyboard(Fixture& native) {
    std::array<u8, 128> held{};
    for (unsigned raw : {0, 12, 39, 40, 71, 86, 102, 110}) held[raw] = 1;
    native.ram.write8(keys - 1, 0xa9);
    native.ram.write8(keys + 6, 0xc8);
    xtr_publish_race_keyboard(native.memory, held.data(), held.size(), true);
    constexpr u8 expected[] = {12, 39, 40, 71, 86, 102};
    for (unsigned i = 0; i < 6; ++i)
        check(native.ram.read8(keys + i) == expected[i], "The keyboard must publish the first six held codes");
    check(native.ram.read8(keys - 2) == 0x45, "SDL Escape did not reach Race");
    held.fill(0);
    held[4] = 1;
    xtr_publish_race_keyboard(native.memory, held.data(), held.size(), false);
    check(native.ram.read8(keys - 2) == 0 && native.ram.read8(keys) == 4, "Keyboard release did not update Race");
    for (unsigned i = 1; i < 6; ++i)
        check(native.ram.read8(keys + i) == 0, "An unheld slot retained a stale key");
    check(native.ram.read8(keys - 1) == 0xa9 && native.ram.read8(keys + 6) == 0xc8,
          "The SDL input sample touched a neighboring Race latch");
    for (const unsigned raw : {0x50, 0x51, 0x52}) {
        held[raw] = 1;
        xtr_publish_race_keyboard(native.memory, held.data(), held.size(), false);
        check(native.ram.read8(keys - 2) == raw, "SDL camera shortcut did not reach the original Race command");
        xtr_publish_race_keyboard(native.memory, held.data(), held.size(), true);
        check(native.ram.read8(keys - 2) == 0x45, "SDL camera shortcut swallowed Escape");
        held[raw] = 0;
    }
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored Race.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        run_cases(original, native);
        check_sdl_keyboard(native);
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
