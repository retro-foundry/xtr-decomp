#include "blocks.hpp"
#include "menu_preview.h"
#include "program_image.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 course = 0x18000, stop = 0x17100;
constexpr u32 mode = 0x8785f2, records = 0x878b3c, current = 0x878560;
constexpr u32 wait = 0x878b30, primary = 0x878b32, secondary = 0x878b36;
constexpr u32 print = 0x87b570, layout = 0x8712e8, library = 0x86a066;
constexpr u32 record_size = 0x26;
using Line = std::tuple<std::string, u16, u16, u16>;

void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrMenuMemory memory{&ram, [](void* context, u32 address, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(context);
        auto* p = ram.host_ptr(address);
        check(p && ram.host_ptr(address + size - 1) == p + size - 1, "Invalid preview fixture memory");
        return p;
    }};
    std::vector<Line> lines;
    bool drew_layout = false, released = false;

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
        ram.write32(XTR_PREVIEW_COURSE, course);
        ram.write32(0x8785d0, library);
    }

    void text(u32 address, std::string_view value) {
        for (const char c : value) ram.write8(address++, static_cast<u8>(c));
        ram.write8(address, 0);
    }

    void collect(u32 address, u16 col, u16 row, u16 style) {
        std::string text;
        for (unsigned i = 0; i < 64; ++i) {
            const char c = static_cast<char>(ram.peek8(address + i));
            if (!c) {
                lines.emplace_back(text, col, row, style);
                return;
            }
            text.push_back(c);
        }
        throw std::runtime_error("Unterminated preview text");
    }

    M68kState run(u32 pc, u32 end) {
        M68kState cpu{};
        cpu.pc = pc;
        cpu.a[7] = 0x15000;
        runtime.push32(cpu, stop);
        for (unsigned i = 0; i < 20000; ++i) {
            if (cpu.pc == end) return cpu;
            switch (cpu.pc) {
            case print:
                collect(cpu.a[0], static_cast<u16>(cpu.d[0]), static_cast<u16>(cpu.d[1]),
                        static_cast<u16>(cpu.d[2]));
                break;
            case 0x86c65a: case 0x86c674: break; // Platform synchronization.
            case layout: drew_layout = true; break;
            case library - 0x24: released = true; break;
            default: runtime.step_block(cpu); continue;
            }
            cpu.pc = runtime.pop32(cpu);
        }
        throw std::runtime_error("Original preview did not reach its boundary");
    }
};

void compare(const Fixture& a, const Fixture& b, u32 addr, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (a.ram.peek8(addr + i) == b.ram.peek8(addr + i)) continue;
        std::fprintf(stderr, "Preview RAM differs at %06x. Expected %02x, actual %02x\n", addr + i,
                     a.ram.peek8(addr + i), b.ram.peek8(addr + i));
        throw std::runtime_error("Preview memory mismatch");
    }
}

void verify_names(Fixture& a, Fixture& b) {
    unsigned count = 0;
    for (const u16 kind : {0, 1, 2, 4})
        for (const auto name : {"Road_Circuit_1", "Space_Port_2B", "Toxic_Arena_D", "D", "duplo",
                                "Q-DuploBig_1", "Duplo_Bricks_123", "12345678901234567890123456789012"}) {
            for (auto* f : {&a, &b}) {
                f->ram.write16(mode, kind);
                f->text(course, name);
                for (unsigned i = 0; i < 44; ++i) {
                    f->ram.write8(XTR_PREVIEW_WORLD_NAME + 7 + i, static_cast<u8>(0x32 + i));
                    f->ram.write8(XTR_PREVIEW_RECORD_NAME + i, static_cast<u8>(0x32 + i));
                }
            }
            a.run(0x87074c, 0x870798);
            a.run(0x870976, 0x870994);
            xtr_preview_world_name(b.memory);
            XtrPreviewLine lines[2];
            check(xtr_preview_header(b.memory, lines) == 2, "Preview header row count differs");
            compare(a, b, XTR_PREVIEW_WORLD_NAME, 48);
            compare(a, b, XTR_PREVIEW_RECORD_NAME, 44);
            ++count;
        }
    std::printf("%u preview filename and title derivations matched\n", count);
}

void verify_record(Fixture& a, Fixture& b) {
    const auto paint = [](void* p, XtrPreviewLine line) {
        auto& fixture = *static_cast<Fixture*>(p);
        check(!line.centered, "Unexpected centered record row");
        fixture.collect(line.text, line.column, line.row, line.style);
    };
    unsigned count = 0;
    for (const bool deathmatch : {false, true})
        for (const unsigned rank : {0u, 1u, 255u})
            for (const u16 ticks : {0, 99, 100, 5999, 6000, 12000, 65535})
                for (const bool saved : {false, true}) {
                    for (auto* f : {&a, &b}) {
                        f->text(course, "Road_Circuit_1");
                        f->ram.write16(mode, deathmatch ? 4 : 0);
                        f->ram.write32(current, 0);
                        f->ram.write16(mode + 0x3c, 0xcc55);
                        for (unsigned i = 0; i < rank; ++i)
                            f->text(records + i * record_size, "Toxic_Arena_D");
                        const u32 entry = records + rank * record_size;
                        f->text(entry, saved ? "Road_Circuit_1" : "");
                        f->text(entry + 32, "YOU");
                        f->ram.write16(entry + 36, ticks);
                        f->ram.write8(XTR_PREVIEW_TIME_TEXT + 2, 0);
                        f->lines.clear();
                    }
                    const auto orig = a.run(0x871216, stop);
                    XtrPreviewRecord rec{};
                    const bool drawn = xtr_preview_lap_record(b.memory, &rec, paint, &b);
                    check(drawn != deathmatch, "Deathmatch must not render a lap record");
                    if (drawn)
                        check(orig.a[4] == rec.record && orig.d[4] == rec.minutes, "Lap record address/minutes differ");
                    check(a.lines == b.lines, "Lap record glyph lines differ");
                    compare(a, b, current, 4);
                    compare(a, b, mode + 0x3c, 2);
                    compare(a, b, records + rank * record_size, record_size);
                    compare(a, b, XTR_PREVIEW_TIME_TEXT - 3, 6);
                    ++count;
                }
    std::printf("%u preview record cases matched\n", count);
}

void verify_poll(Fixture& a, Fixture& b) {
    unsigned count = 0;
    for (const bool course_ready : {false, true})
        for (const u16 cooldown : {0, 3, 0xffff})
            for (const u32 p : {0, 4, 16, 32, 48, 1024, 1072})
                for (const u32 s : {0, 16, 1024}) {
                    for (auto* f : {&a, &b}) {
                        f->ram.write8(XTR_PREVIEW_FINISHED, 0);
                        f->ram.write8(XTR_PREVIEW_CANCELLED, 0);
                        f->ram.write32(XTR_PREVIEW_COURSE_DESCRIPTOR, course_ready ? course : 0);
                        f->ram.write16(wait, cooldown);
                        f->ram.write32(primary, p);
                        f->ram.write32(secondary, s);
                        f->drew_layout = f->released = false;
                    }
                    a.run(0x870b0a, stop);
                    const auto poll = xtr_preview_poll(b.memory);
                    check(a.drew_layout == (poll == XTR_PREVIEW_LAYOUT), "Help handoff differs");
                    check(a.released == (course_ready && poll == XTR_PREVIEW_CANCEL), "Cancel handoff differs");
                    compare(a, b, XTR_PREVIEW_FINISHED, 1);
                    compare(a, b, XTR_PREVIEW_CANCELLED, 1);
                    compare(a, b, wait, 2);
                    ++count;
                }
    std::printf("%u preview input cases matched\n", count);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored FrontEnd.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify_names(original, native);
        verify_record(original, native);
        verify_poll(original, native);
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
