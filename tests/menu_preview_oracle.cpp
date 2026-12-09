#include "blocks.hpp"
#include "course_menu.h"
#include "menu_preview.h"
#include "program_image.hpp"
#include "track_picker.h"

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
    std::array<u32, 2> course_results{};
    unsigned course_opens = 0;
    XtrCallbackState catalogue_request{};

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

    u32 open_course(u32 address) {
        check(address == course && course_opens < course_results.size(), "Wrong course or too many attempts");
        if (course_opens)
            check(ram.peek32(XTR_PREVIEW_COURSE_DESCRIPTOR) == 0, "First failure was not published before retry");
        return course_results[course_opens++];
    }

    XtrCallbackState run_menu(u32 entry) {
        XtrCallbackState frame{};
        frame.pc = entry;
        frame.a[7] = 0x15000 - 4;
        ram.write32(frame.a[7], stop);
        struct Context { Fixture& fixture; XtrCallbackState& frame; } context{*this, frame};
        const XtrCourseMenuHost host{memory, &context, [](void* raw, u32 target) {
            auto& ctx = *static_cast<Context*>(raw);
            auto& f = ctx.frame;
            switch (target) {
            case 0x86c674: break;
            case 0x9fb1ba:
                ctx.fixture.catalogue_request = f;
                f.d[0] = 0; // Record catalogue arguments without painting the empty fixture.
                break;
            case library - 0x1e:
                check(f.d[0] == 10 && f.d[1] == 0 && f.a[6] == library, "Wrong C course open arguments");
                f.d[0] = ctx.fixture.open_course(f.a[0]);
                break;
            case library - 0x24: ctx.fixture.released = true; break;
            default: check(false, "Unexpected C course menu host call"); break;
            }
        }, [](void*, bool) {},
        [](void* raw, bool is_layout, u32 name) {
            check(name == (is_layout ? XTR_PREVIEW_LAYOUT_NAME : XTR_PREVIEW_WORLD_NAME), "Wrong preview asset name slot");
            if (is_layout) static_cast<Context*>(raw)->fixture.drew_layout = true;
            return true;
        },
        [](void* raw, XtrPreviewLine line) {
            static_cast<Context*>(raw)->fixture.collect(line.text, line.column, line.row, line.style);
        }, [](void*, unsigned, unsigned, unsigned, unsigned) {return true;}};
        bool awaiting = false;
        const auto fault = xtr_course_menu_step(&frame, &host, &awaiting);
        check(!fault.reason, "C course menu step failed");
        check(frame.pc == stop && frame.a[7] == 0x15000, "C course menu did not unwind its callback");
        return frame;
    }

    M68kState run(u32 pc, u32 end, u32 d0 = 0) {
        M68kState cpu{};
        cpu.pc = pc;
        cpu.d[0] = d0;
        cpu.a[7] = 0x15000;
        runtime.push32(cpu, stop);
        for (unsigned i = 0; i < 20000; ++i) {
            if (cpu.pc == end) return cpu;
            switch (cpu.pc) {
            case print:
                collect(cpu.a[0], static_cast<u16>(cpu.d[0]), static_cast<u16>(cpu.d[1]),
                        static_cast<u16>(cpu.d[2]));
                break;
            case 0x86c65a: case 0x86c674: case 0x86d558: case 0x86d69c: case 0x870e06:
                break; // Platform synchronization and removable-media services.
            case 0x870ff8: cpu.pc = 0x87100c; continue; // The original hosted copper bypass.
            case layout: drew_layout = true; break;
            case library - 0x1e:
                check(cpu.d[0] == 10 && cpu.d[1] == 0, "Wrong course open arguments");
                cpu.d[0] = open_course(cpu.a[0]);
                break;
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

void verify_layout_and_picker(Fixture& a, Fixture& b) {
    for (const auto name : {"Road_Circuit_1", "Ace_Duplo_2", "Toxic_Refinery_3*",
                            "Alexi's_Magic_Beach_D", "testtrack_3", "Space_Port_2B"}) {
        for (auto* f : {&a, &b}) {
            f->text(course, name);
            f->text(XTR_PREVIEW_LAYOUT_NAME, "Layouts/");
            for (unsigned i = 8; i < 40; ++i)
                f->ram.write8(XTR_PREVIEW_LAYOUT_NAME + i, static_cast<u8>(i));
        }
        a.run(0x870d16, 0x870d36);
        xtr_preview_layout_name(b.memory);
        compare(a, b, XTR_PREVIEW_LAYOUT_NAME, 40);
    }

    unsigned queries = 0, exits = 0;
    for (const u16 kind : {0, 1, 4})
        for (const u16 previous : {0, 1, 4, 0xffff})
            for (const bool media : {false, true}) {
                for (auto* f : {&a, &b}) {
                    f->ram.write8(0x87645e, media ? 0xff : 0);
                    f->ram.write16(mode, kind);
                    f->ram.write8(mode + 0x68, 0xb8);
                    f->ram.write16(XTR_PICKER_SELECTED, 23);
                    f->ram.write16(0x877c36, previous);
                    f->ram.write16(0x877c34, 0x3a88);
                }
                const auto cpu = a.run(0x870ee6, 0x870f3a);
                b.run_menu(0x870ee6);
                const auto& query = b.catalogue_request;
                check(cpu.d[0] == query.d[0] && cpu.a[0] == query.a[0] && cpu.a[1] == query.a[1] &&
                      static_cast<u16>(cpu.d[1]) == static_cast<u16>(query.d[1]) &&
                      static_cast<u8>(cpu.d[2]) == static_cast<u8>(query.d[2]) &&
                      static_cast<u16>(cpu.d[3]) == static_cast<u16>(query.d[3]), "Picker catalogue arguments differ");
                compare(a, b, XTR_PICKER_SELECTED, 2);
                compare(a, b, 0x877c36, 2);
                ++queries;
            }
    for (const u16 count : {0, 1, 104}) {
        for (auto* f : {&a, &b}) {
            f->ram.write8(XTR_PICKER_DONE, 0x66);
            f->ram.write8(XTR_PREVIEW_CANCELLED, 0);
        }
        a.run(0x870f40, count ? 0x870f5e : stop, count);
        xtr_track_picker_loaded(b.memory, count);
        compare(a, b, XTR_PICKER_COUNT, 2);
        compare(a, b, XTR_PICKER_DONE, 1);
        compare(a, b, XTR_PREVIEW_CANCELLED, 1);
        if (count) {
            a.run(0x870ff2, stop);
            xtr_track_picker_activate(b.memory);
            compare(a, b, XTR_PICKER_DONE, 1);
            compare(a, b, 0x876418, 4);
        }
    }
    for (const u16 selected : {0, 1, 103, 0x4ab1, 0xffff})
        for (const bool cancelled : {false, true}) {
            for (auto* f : {&a, &b}) {
                f->ram.write16(XTR_PICKER_SELECTED, selected);
                f->ram.write32(0x878552, XTR_PICKER_CATALOGUE);
                f->ram.write8(XTR_PREVIEW_CANCELLED, cancelled ? 0xff : 0);
            }
            a.run(0x871018, 0x871058);
            b.run_menu(0x871018);
            compare(a, b, XTR_PREVIEW_COURSE, 6);
            compare(a, b, 0x876894, 2);
            compare(a, b, 0x8768c7, 1);
            ++exits;
        }
    std::printf("6 layout filenames, %u catalogue queries, 3 loads and %u picker exits matched\n",
                queries, exits);
}

void verify_record(Fixture& a, Fixture& b) {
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
                    const auto port = b.run_menu(0x871216);
                    if (!deathmatch)
                        check(orig.a[4] == port.a[4] && orig.d[4] == port.d[4], "Lap record address/minutes differ");
                    else check(b.lines.empty(), "Deathmatch must not render a lap record");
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
    b.text(course, "Road_Circuit_1");
    b.text(XTR_PREVIEW_LAYOUT_NAME, "Layouts/");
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
                        f->lines.clear();
                    }
                    a.run(0x870b0a, stop);
                    const auto port = b.run_menu(0x870a6e);
                    check(a.drew_layout == b.drew_layout, "Help handoff differs");
                    check(a.released == b.released, "Cancel handoff differs");
                    check(port.d[0] == !course_ready, "Wrong C preview descriptor flag");
                    compare(a, b, XTR_PREVIEW_FINISHED, 1);
                    compare(a, b, XTR_PREVIEW_CANCELLED, 1);
                    compare(a, b, wait, 2);
                    ++count;
                }
    std::printf("%u preview input cases matched\n", count);
}

void verify_course_open(Fixture& a, Fixture& b) {
    const std::array<std::array<u32, 2>, 3> cases{{{0x19000, 0}, {0, 0x1a000}, {0, 0}}};
    for (const auto& results : cases) {
        for (auto* f : {&a, &b}) {
            f->course_results = results;
            f->course_opens = 0;
            f->ram.write8(0x87645e, 0); // Bundled CD, no removable-media requester.
            f->ram.write8(XTR_PREVIEW_CANCELLED, 0);
            f->ram.write32(XTR_PREVIEW_COURSE_DESCRIPTOR, 0xffffffff);
            f->ram.write16(mode, 4);
            f->lines.clear();
        }
        a.run(0x870b9e, stop);
        b.run_menu(0x870932);
        check(a.course_opens == b.course_opens && a.course_opens == (results[0] == 0 ? 2u : 1u),
              "Course retry count differs");
        compare(a, b, XTR_PREVIEW_COURSE_DESCRIPTOR, 4);
        compare(a, b, XTR_PREVIEW_CANCELLED, 1);
    }
    std::printf("Three CD preview open outcomes matched original code\n");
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
        verify_course_open(original, native);
        verify_layout_and_picker(original, native);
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
