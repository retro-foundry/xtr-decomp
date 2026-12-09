#include "blocks.hpp"
#include "program_image.hpp"
#include "race_effects.h"
#include "amiga_recomp/runtime.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 slot = 0x90355a, active = slot - 2, dispatch = 0x918928;
constexpr u32 vectors = 0x8e2d7c, angles = 0x8e38bc, mode = 0x8e1540;
constexpr u32 routes = 0x8e1fbe, route_count = 0x8e1f9e, seed = 0x91cd88, global_cue = 0x9202b0;
constexpr u32 car = 0x13000, object = 0x13200, points = 0x13300, stack = 0x14000;
constexpr u32 step_end = 0x91891a, burst = 0x91844a, moving_impact = 0x918892;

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
            check(first && ram.host_ptr(address + bytes - 1) == first + bytes - 1, "Noncontiguous oracle fixture");
            return first;
        },
        vectors, 0, angles,
    };

    explicit Fixture(const xtr::ProgramImage& image) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
    }

    void initialize(u16 kind, u16 heading, u32 x, u32 z) {
        std::fill_n(ram.host_ptr(slot), XTR_PROJECTILE_BYTES, 0x5a);
        std::fill_n(ram.host_ptr(car), 0xc0, 0xa5);
        std::fill_n(ram.host_ptr(object), XTR_EFFECT_OBJECT_BYTES, 0x56);
        ram.write16(active, 4);
        ram.write8(global_cue, 0x57);
        ram.write32(seed, 0x4b62b32a);
        ram.write16(slot, kind);
        ram.write32(slot + 2, object);
        ram.write32(slot + 16, x);
        ram.write32(slot + 20, z);
        ram.write16(slot + 10, heading);
    }

    u32 original_step(u16 kind) {
        M68kState cpu{};
        cpu.pc = ram.read32(dispatch + 4 * kind);
        cpu.a[2] = slot;
        cpu.a[7] = stack;
        for (unsigned i = 0; i < 256; ++i) {
            if (cpu.pc == step_end || cpu.pc == burst || cpu.pc == moving_impact) {
                check(cpu.a[7] == stack, "Original step left the stack unbalanced");
                return cpu.pc;
            }
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original step exceeded its instruction bound");
    }

    u32 native_step(u16 kind) {
        u8* shot = ram.host_ptr(slot);
        switch (kind) {
        case 3:
            return xtr_tick_homing_projectile(memory, shot, ram.read16(mode)).on_course ? step_end : burst;
        case 12:
            xtr_roll_waypoint_cue(ram.host_ptr(seed), ram.host_ptr(global_cue));
            [[fallthrough]];
        case 2:
            xtr_tick_waypoint_projectile(memory, shot, ram.read32(routes), ram.read16(route_count));
            return step_end;
        case 4: case 13: case 15: {
            const bool moving = kind != 4;
            const auto arc = xtr_tick_ballistic_projectile(memory, shot, ram.host_ptr(active), moving);
            return moving && arc.landed ? moving_impact : step_end;
        }
        default:
            throw std::runtime_error("Unexpected test kind");
        }
    }
};

u32 compare(Fixture& original, Fixture& native, u16 kind, unsigned number) {
    const auto expected = original.original_step(kind), actual = native.native_step(kind);
    if (expected != actual) {
        std::fprintf(stderr, "Kind %u case %u reached %06x, expected %06x\n", kind, number, actual, expected);
        throw std::runtime_error("Projectile continuation differs");
    }
    const std::array regions{
        std::pair{active, 2u + XTR_PROJECTILE_BYTES}, std::pair{car, 0xc0u},
        std::pair{object, static_cast<u32>(XTR_EFFECT_OBJECT_BYTES)}, std::pair{seed, 4u},
        std::pair{global_cue, 1u},
    };
    for (const auto [address, bytes] : regions)
        for (u32 i = 0; i < bytes; ++i) {
            const auto a = native.ram.read8(address + i);
            const auto b = original.ram.read8(address + i);
            if (a != b) {
                std::fprintf(stderr, "Kind %u case %u at %06x has %02x, expected %02x\n", kind, number, address + i, a, b);
                throw std::runtime_error("Projectile state differs");
            }
        }
    return expected;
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
        constexpr std::array deltas{0, 1, -1, 129, -130, 130, 131, -220, 220, 221, 290, -291, -380, 381, 2100, -2100};
        constexpr std::array headings{0, 1, 176, 179, 180, 182, 359, 360, 540, 717, 719};
        unsigned homing = 0, escapes = 0, warnings = 0;
        for (const int dx : deltas)
            for (const int dz : deltas)
                for (const u16 heading : headings) {
                    const u32 x = homing % 2 ? 0x100 : 0x28408000, z = homing % 3 ? 0x35200000 : 0x60;
                    for (auto* fixture : {&original, &native}) {
                        fixture->initialize(3, heading, x, z);
                        auto& ram = fixture->ram;
                        ram.write32(slot + 12, car);
                        ram.write32(car + 0x6c, x + 0x20000u * static_cast<u32>(dx) + (homing % 2 ? 0 : 0x10000u));
                        ram.write32(car + 0x70, z + 0x20000u * static_cast<u32>(dz));
                        ram.write16(slot + 24, static_cast<u16>(homing % 22));
                        ram.write16(mode, homing % 5 < 2 ? 0xffff : 2);
                    }
                    escapes += compare(original, native, 3, homing++) == burst;
                    warnings += original.ram.read8(car + 0xb4) == 14;
                }
        check(escapes && warnings, "Homing cases missed the course edge or target cue");

        unsigned waypoint = 0, advanced = 0, wrapped = 0, cue = 0;
        constexpr std::array<u32, 7> distances{0, 1, 99, 100, 729, 8100, 0x7fffffff};
        for (const u16 kind : {2, 12})
            for (u16 index = 0; index < 3; ++index)
                for (const u32 closest : distances)
                    for (const u16 heading : headings) {
                        for (auto* fixture : {&original, &native}) {
                            fixture->initialize(kind, heading, waypoint % 2 ? 0x04320000 : 0x00020000, 0x04140000);
                            auto& ram = fixture->ram;
                            ram.write16(slot + 12, index);
                            ram.write32(slot + 24, closest);
                            ram.write32(routes, points);
                            ram.write16(route_count, 3);
                            ram.write32(points, 0x01f301f9);
                            ram.write32(points + 4, 0x020f0212);
                            ram.write32(points + 8, 0x024b0275);
                            if (waypoint % 2) ram.write32(seed, 0x80); // Produces the rare cue.
                        }
                        compare(original, native, kind, waypoint++);
                        const auto next = original.ram.read16(slot + 12);
                        advanced += next > index;
                        wrapped += !next && index != 0;
                        cue += original.ram.read8(global_cue) == 8;
                    }
        check(advanced && wrapped && cue, "Waypoint cases missed advance, wrap or global cue");

        unsigned arcs = 0, impacts = 0, retired = 0;
        for (const u16 kind : {4, 13, 15})
            for (const u16 heading : headings)
                for (const int speed : {-96, 0, 67, 200})
                    for (const int velocity : {-900, -1, 0, 100, 32767}) {
                        for (auto* fixture : {&original, &native}) {
                            fixture->initialize(kind, heading, arcs % 2 ? 0x2000 : 0x04120000, 0x04100000);
                            fixture->ram.write16(slot + 8, static_cast<u16>(speed));
                            fixture->ram.write16(slot + 12, static_cast<u16>(velocity));
                            fixture->ram.write16(slot + 24, arcs % 3 ? 520 : 0);
                        }
                        impacts += compare(original, native, kind, arcs++) == moving_impact;
                        retired += original.ram.read16(slot) == 0;
                    }
        check(impacts && retired, "Ballistic cases missed one of the two landing paths");
        std::printf("%u homing (%u bursts, %u warnings), %u waypoint (%u advances, %u wraps, %u cues), "
                    "%u ballistic (%u impact handoffs, %u retirements) matched\n",
                    homing, escapes, warnings, waypoint, advanced, wrapped, cue, arcs, impacts, retired);
        return 0;
    } catch (const std::exception& problem) {
        std::fprintf(stderr, "%s\n", problem.what());
        return 1;
    } catch (const FatalError& problem) {
        std::fprintf(stderr, "%s at %06x\n", problem.reason, problem.address);
        return 1;
    }
}
