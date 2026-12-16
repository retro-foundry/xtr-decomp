#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "race_hit_step.h"
#include "race_weapon_step.h"
#include "race_vehicle_contact.h"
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
constexpr u32 car = 0x8e16da, vectors = 0x8e2d7c, seed = 0x91cd88, cue = 0x9202b0;
constexpr u32 objects = 0x12000, definitions = 0x12100, art = 0x12200, stack = 0x15000, stop = 0x17100;
constexpr u32 transient = 0x903b1e, transient_last = 0x9047e6, course_last = 0x9047e8;
constexpr u32 slots = 0x904484, slots_last = 0x904482;

enum Test {
    empty, x_miss, z_miss, tangent, diagonal_miss, cosmetic, level, near_below, far_below, far_above,
    top_glance, top_glance_edge, top_inside, typed_top, underside, hollow, sheltered,
    start_hole, middle_hole, resume_contact, resume_end, glance_then_contact, two_glances,
    far_before_hole, far_last, largest_x_offset, wrapped_x_offset,
    count,
};

enum ResponseTest {
    cash, ignored_cash, push, ignored_push, fade, spin, shielded_spin, rebound, hold_position, response_count,
};

void check(bool condition, const char* what) {
    if (!condition) throw std::runtime_error(what);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    XtrEffectMemory memory{
        &ram,
        [](void* opaque, u32 address, u32 bytes) {
            auto& ram = *static_cast<GuestMemory*>(opaque);
            auto* begin = ram.host_ptr(address);
            check(begin && ram.host_ptr(address + bytes - 1) == begin + bytes - 1, "Noncontiguous contact fixture");
            return begin;
        },
        vectors, 0x908000, 0x8e38bc,
    };

    explicit Fixture(const xtr::ProgramImage& image) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        ram.write32(0x8e154a, memory.decay_sprite_bank);
    }

    void object(unsigned i, unsigned sample, int dx, int dz, int rise, u16 type = 0,
                bool solid = true, bool low_ceiling = true) {
        const auto record = objects + i * 16;
        const auto def = definitions + i * 32;
        const auto sprite = art + i * 64;
        const int offset_x = 4 - int(sample % 16), offset_z = int(sample % 9) - 3;
        const int height = sample & 1u ? 10 : 0;
        ram.write16(record + 2, static_cast<u16>(400 + dx - offset_x));
        ram.write16(record + 4, static_cast<u16>(520 + dz - offset_z));
        ram.write16(record + 6, static_cast<u16>(100 + rise - height));
        ram.write32(record + 8, def);
        ram.write16(def, static_cast<u16>(offset_x * 128 + 23));
        ram.write16(def + 8, static_cast<u16>(offset_z * 128 + 18));
        ram.write16(def + 0x10, height ? 20 + (height << 5) : 0xfed4);
        ram.write16(def + 0x14, low_ceiling ? 0xfffd : 0x4);
        ram.write16(def + 0x16, solid ? 2 : 0);
        ram.write16(def + 0x18, type);
        ram.write32(def + 0x1a, sprite + 16);
        const int frame = sample & 2u ? 1 : -2;
        ram.write16(sprite + 18, static_cast<u16>(frame));
        ram.write16(sprite + 24 + frame * 8, 34);
        ram.write16(sprite + 26 + frame * 8, 28);
    }

    M68kState initialize(Test kind, unsigned sample) {
        std::fill_n(ram.host_ptr(car), 0xe2, static_cast<u8>(30 + sample));
        std::fill_n(ram.host_ptr(objects), 0x500, 0);
        ram.write32(0x902352, objects);
        ram.write16(course_last, kind == empty ? 0xffff :
                              (kind == middle_hole || kind == resume_contact || kind == glance_then_contact ||
                               kind == two_glances || kind == far_before_hole || kind == far_last ||
                               kind == largest_x_offset || kind == wrapped_x_offset) ? 1 : 0);
        ram.write16(car + 0x78, 100);
        ram.write16(car + 0x7c, 32);
        ram.write16(car + 0x80, 14);
        const std::array<u16, 6> speeds = {0, 0x2367, 0x5401, 0xffff, 0xce72, 0xa341};
        ram.write16(car + 0x64, speeds[sample % speeds.size()]);
        ram.write16(car + 0x66, sample & 1u ? 0xf113 : 0x1256);
        ram.write32(car + 0x56, sample & 2u ? 55 : 0x78922);
        ram.write16(car + 0x68, sample & 4u ? 0 : 711);
        ram.write32(seed, sample % 5 ? 0x8c71d201u + sample * 52802u : 0);
        ram.write8(cue, static_cast<u8>(0x65 + sample));

        switch (kind) {
        case empty: case resume_end: break;
        case x_miss: object(0, sample, 78, 0, 0); break;
        case z_miss: object(0, sample, 0, -78, 0); break;
        case tangent: object(0, sample, 32, 0, 0); break;
        case diagonal_miss: object(0, sample, 24, 24, 0); break;
        case cosmetic: object(0, sample, 0, 0, 12, 3); break;
        case level: object(0, sample, 1, -7, 0); break;
        case near_below: object(0, sample, 1, -7, 16, 4); break;
        case far_below: object(0, sample, 0, 0, 20); break;
        case far_above: object(0, sample, 0, 0, -26); break;
        case top_glance: object(0, sample, -5, 4, -25); break;
        case top_glance_edge: object(0, sample, -5, 4, -16); break;
        case top_inside: object(0, sample, -5, 4, -15); break;
        case typed_top: object(0, sample, 0, 0, -25, 1); break;
        case underside: object(0, sample, 0, 0, 12); break;
        case hollow: object(0, sample, 0, 0, 12, 0, false); break;
        case sheltered: object(0, sample, 0, 0, 12, 0, true, false); break;
        case start_hole: object(1, sample, 0, 0, 0); break;
        case middle_hole:
            object(0, sample, -78, 0, 0);
            object(2, sample, 0, 0, 0);
            break;
        case resume_contact: object(1, sample, 0, 0, 0); break;
        case glance_then_contact: case two_glances:
            object(0, sample, 0, 0, -25);
            object(1, sample, 0, 0, kind == two_glances ? -24 : 0);
            break;
        case far_before_hole: case far_last:
            object(0, sample, 9000, 0, 0);
            object(2, sample, kind == far_last ? -9000 : 0, 0, 0);
            break;
        case largest_x_offset: case wrapped_x_offset:
            object(0, sample, 0, 0, 0);
            ram.write16(objects + 2, static_cast<u16>(400 + 256 + (kind == wrapped_x_offset ? 32768 : 0)));
            ram.write16(definitions, 0x8000);
            object(1, sample, 9000, 0, 0);
            break;
        case count: throw std::logic_error("Invalid track contact scenario");
        }

        M68kState cpu;
        for (u32 i = 0; i < 8; ++i) {
            cpu.d[i] = 0x87345126u + i * 0x105501u + sample;
            cpu.a[i] = 0x546f10u + i * 0x120u + sample * 2;
        }
        cpu.d[0] = (400u << 17) + sample * 257;
        cpu.d[1] = (520u << 17) + sample * 933;
        cpu.a[4] = car;
        cpu.a[7] = stack;
        cpu.set_ccr(static_cast<u8>(sample));
        cpu.pc = XTR_HIT_PROP_SCAN;
        if (kind == resume_contact || kind == resume_end) {
            cpu.pc = XTR_HIT_PROP_RESUME;
            cpu.d[2] = (cpu.d[0] << 16) | 400;
            cpu.d[3] = (cpu.d[1] << 16) | 520;
            cpu.d[4] = (cpu.d[4] & 0xffff0000u) | 77;
            cpu.d[7] = (cpu.d[7] & 0xffff0000u) | (kind == resume_contact ? 1u : 0u);
            cpu.a[1] = objects;
            cpu.a[3] = 16;
        }
        runtime.push32(cpu, stop);
        return cpu;
    }

    M68kState initialize_response(ResponseTest kind, unsigned sample) {
        auto cpu = initialize(level, sample);
        cpu.pc = XTR_HIT_PROP_RESPONSE;
        cpu.a[1] = objects;
        cpu.a[2] = definitions;
        cpu.a[6] = kind == hold_position ? 0xffffffffu : 0x34000;
        ram.write16(car + 2, kind == ignored_cash || kind == ignored_push ? 0 : 0xffff);
        ram.write16(car + 0x2c, kind == shielded_spin ? 0xfffb : 0x0003);
        ram.write16(car + 0x5a, static_cast<u16>((63 * sample) % 720));
        ram.write16(car + 0x68, static_cast<u16>((523 + 46 * sample) % 720));
        ram.write32(car + 0x6c, sample & 4u ? 0xfff8fff7 : 0xf00000);
        ram.write32(car + 0x70, sample & 2u ? 0x10001 : 0xf00000);
        ram.write32(car + 0xa6, sample & 2u ? 0xffffffe0u : 5100u);
        ram.write16(car + 0xc8, sample & 1u ? 1 : 0x40);
        ram.write8(0x8e14b9, static_cast<u8>(sample));
        for (unsigned i = 0; i < 900; ++i)
            ram.write16(vectors + 2 * i, static_cast<u16>((i * 857u) % 65536u + 2797u));
        if (sample % 5 == 0) ram.write16(car + 0x66, 1); // Zero after division still gets a rebound kick.
        else if (sample & 1u) ram.write16(car + 0x66, 0x0016);
        ram.write16(objects + 0xc, kind == cash || kind == ignored_cash ? 0x179 : 0);
        ram.write16(definitions + 0x18, kind == fade ? 0xffff : kind == spin || kind == shielded_spin ? 4 :
                                           kind == ignored_push || kind == push ? 1 : 0);
        ram.write32(definitions + 0x1e, sample % 4 ? 0x1212bc : 0);
        std::fill_n(ram.host_ptr(transient), course_last + 2 - transient, 0x65);
        ram.write16(course_last, 0);
        const auto fill = sample % 3;
        ram.write16(transient_last, fill == 0 ? 0xffff : fill == 1 ? 1 : 149);
        ram.write16(slots_last, fill == 0 ? 0xffff : fill == 1 ? 1 : 47);
        ram.write16(transient + 2 + 16 * 2, sample & 1u ? 0 : 0xffff);
        ram.write16(transient + 2 + 16 * 3, 0xffff);
        ram.write32(slots + 2 + 18 * 2, 0);
        return cpu;
    }

    unsigned run_original(M68kState& cpu) {
        unsigned glances = 0;
        for (unsigned i = 0; i < 1024; ++i) {
            if (cpu.pc == stop || cpu.pc == XTR_HIT_PROP_RESPONSE || cpu.pc == XTR_HIT_PRIMARY_BEGIN)
                return glances;
            glances += cpu.pc == 0x9142e6;
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original contact scan exceeded its instruction bound");
    }

    void run_original_response(M68kState& cpu) {
        for (unsigned i = 0; i < 4096; ++i) {
            if (cpu.pc == XTR_HIT_PROP_RESUME || cpu.pc == XTR_VEHICLE_SWEEP ||
                cpu.pc == XTR_VEHICLE_RESTORE || cpu.pc == XTR_PROJECTILE_WRECK || cpu.pc == XTR_HIT_CONTACT_END)
                return;
            runtime.step_block(cpu);
        }
        throw std::runtime_error("Original course response exceeded its instruction bound");
    }
};

void compare(Fixture& original, Fixture& native, Test kind, unsigned sample, unsigned& contacts,
             unsigned& glances, unsigned& wrecks) {
    auto expect = original.initialize(kind, sample);
    auto actual = native.initialize(kind, sample);
    const auto expected_glances = original.run_original(expect);
    unsigned actual_glances = 0;
    run_native_frame(actual, [&](auto* frame) { return xtr_hit_scan_props(frame, native.memory, &actual_glances); });
    if (expect.pc != actual.pc || expect.ccr() != actual.ccr() || expected_glances != actual_glances)
        std::fprintf(stderr, "Route/CCR/glances case %d/%u: %06x/%u/%u != %06x/%u/%u\n", kind, sample,
                     expect.pc, expect.ccr(), expected_glances, actual.pc, actual.ccr(), actual_glances);
    check(expect.pc == actual.pc && expect.ccr() == actual.ccr() && expected_glances == actual_glances,
          "Track contact route or condition mismatch");
    for (unsigned i = 0; i < 8; ++i) {
        if (expect.d[i] != actual.d[i] || expect.a[i] != actual.a[i])
            std::fprintf(stderr, "Register %u case %d/%u: D %08x != %08x, A %08x != %08x\n", i, kind, sample,
                         expect.d[i], actual.d[i], expect.a[i], actual.a[i]);
        check(expect.d[i] == actual.d[i] && expect.a[i] == actual.a[i], "Track contact scratch mismatch");
    }
    check(std::equal(original.ram.host_ptr(car), original.ram.host_ptr(car) + 0xe2, native.ram.host_ptr(car)) &&
          std::equal(original.ram.host_ptr(objects), original.ram.host_ptr(objects) + 0x500, native.ram.host_ptr(objects)) &&
          original.ram.read32(seed) == native.ram.read32(seed) && original.ram.read8(cue) == native.ram.read8(cue),
          "Track contact car, course, random seed or audio mismatch");
    contacts += expect.pc == XTR_HIT_PROP_RESPONSE;
    glances += expected_glances;
    wrecks += expect.pc == stop;
}

void compare_response(Fixture& original, Fixture& native, ResponseTest kind, unsigned sample) {
    auto expect = original.initialize_response(kind, sample);
    auto actual = native.initialize_response(kind, sample);
    original.run_original_response(expect);
    check(run_native_frame(actual, [&](auto* frame) { return xtr_hit_prop_response(frame, native.memory, nullptr); }),
          "Native course response rejected a valid layout");
    if (expect.pc != actual.pc || expect.ccr() != actual.ccr())
        std::fprintf(stderr, "Response route/CCR %d/%u: %06x/%u != %06x/%u\n", kind, sample,
                     expect.pc, expect.ccr(), actual.pc, actual.ccr());
    check(expect.pc == actual.pc && expect.ccr() == actual.ccr(), "Course response route or condition mismatch");
    for (unsigned i = 0; i < 8; ++i) {
        if (expect.d[i] != actual.d[i] || expect.a[i] != actual.a[i])
            std::fprintf(stderr, "Response register %u case %d/%u: D %08x != %08x, A %08x != %08x\n", i, kind, sample,
                         expect.d[i], actual.d[i], expect.a[i], actual.a[i]);
        check(expect.d[i] == actual.d[i] && expect.a[i] == actual.a[i], "Course response scratch mismatch");
    }
    for (const auto [address, size] : {std::pair{car, 0xe2u}, std::pair{objects, 0x500u},
                                      std::pair{transient, course_last + 2 - transient},
                                      std::pair{seed, 4u}, std::pair{cue, 1u}}) {
        const auto src = original.ram.host_ptr(address), dst = native.ram.host_ptr(address);
        const auto diff = std::mismatch(src, src + size, dst);
        if (diff.first != src + size)
            std::fprintf(stderr, "Response RAM case %d/%u at %06x: %02x != %02x\n", kind, sample,
                         address + static_cast<u32>(diff.first - src), *diff.first, *diff.second);
        check(diff.first == src + size, "Course response RAM mismatch");
    }
    const u32 expected_pc = kind == rebound ? u32{XTR_VEHICLE_SWEEP} : kind == hold_position ? u32{XTR_VEHICLE_RESTORE} :
                            kind == fade ? u32{XTR_PROJECTILE_WRECK} : kind == spin || kind == shielded_spin ?
                            XTR_HIT_CONTACT_END : XTR_HIT_PROP_RESUME;
    check(expected_pc == expect.pc, "Course response fixture did not reach its intended branch");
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
        unsigned contacts = 0, glances = 0, wrecks = 0;
        constexpr unsigned samples = 24;
        for (unsigned kind = 0; kind < count; ++kind)
            for (unsigned sample = 0; sample < samples; ++sample)
                compare(original, native, static_cast<Test>(kind), sample, contacts, glances, wrecks);
        check(contacts == 13 * samples && glances == 5 * samples && wrecks == samples,
              "Track contact fixtures did not reach the expected collision branches");
        std::printf("%u course contact scans matched (%u dispatched contacts, %u glances, %u underside crashes)\n",
                    count * samples, contacts, glances, wrecks);
        for (unsigned kind = 0; kind < response_count; ++kind)
            for (unsigned sample = 0; sample < samples; ++sample)
                compare_response(original, native, static_cast<ResponseTest>(kind), sample);
        std::printf("%u course responses matched across all nine branches\n", response_count * samples);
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
