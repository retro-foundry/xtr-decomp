#include "blocks.hpp"
#include "amiga_recomp/fragment_68020.hpp"
#include "menu_text_abi.hpp"
#include "program_image.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stack = 0x15000, stop = 0x17100, text = 0x18000, font = 0x18400;
constexpr u32 script = 0x1c000, lines = 0x1c200, title_page = 0x8773e8, title_script = 0x8773e4;
constexpr u32 font_base = 0x876630, font_table = 0x87b5b6, glyph_entry = 0x87b5ce;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Glyph {
    u8 ch;
    u16 column, row;
    u32 font_index;
    bool operator==(const Glyph&) const = default;
};

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    std::vector<Glyph> glyphs;
    const XtrMenuMemory memory{&ram, [](void* opaque, u32 address, u32 bytes) {
        auto& ram = *static_cast<GuestMemory*>(opaque);
        auto* p = ram.host_ptr(address);
        check(p && ram.host_ptr(address + bytes - 1) == p + bytes - 1, "Noncontiguous text fixture");
        return p;
    }};

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        ram.write32(font_base, font);
        for (unsigned i = 0; i < 5; ++i) ram.write32(font_table + i * 4, font + i * 0xa00);
        if (original) generated::install_blocks(runtime.blocks());
    }

    M68kState initialize(u32 entry, unsigned sample, u32 address = text) {
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = 0x54d16200u + 0x31297u * i + sample * 23u;
            cpu.a[i] = 0x835509u + 0x516u * i + sample * 8u;
        }
        cpu.a[0] = address;
        cpu.a[7] = stack;
        cpu.pc = entry;
        cpu.set_ccr(static_cast<u8>(sample & 31u));
        runtime.push32(cpu, stop);
        glyphs.clear();
        return cpu;
    }

    void run(M68kState& cpu) {
        for (unsigned i = 0; i < 8192 && cpu.pc != stop; ++i) {
            if (cpu.pc == glyph_entry) {
                glyphs.push_back({static_cast<u8>(cpu.d[0]), static_cast<u16>(cpu.d[1]), static_cast<u16>(cpu.d[2]),
                                  (ram.peek32(XTR_MENU_TEXT_STYLE) - font) / 0xa00});
                cpu.pc = runtime.pop32(cpu); // Existing SDL glyph hook is a leaf.
            } else if (cpu.pc == 0x87b6e2) {
                sem::logic_flags32(cpu, 0); // SDL clears its text layer.
                cpu.pc = runtime.pop32(cpu);
            } else if (cpu.pc == 0x86f6ce) {
                cpu.pc = 0x86f6e2; // SDL has no beam wait or hardware list install.
            } else runtime.step_block(cpu);
        }
        check(cpu.pc == stop, "Original menu text did not return");
    }

    bool print(M68kState& cpu) {
        return xtr::print_menu_text(cpu, memory, [](void* context, u8 c, u16 column, u16 row, u32 style) {
            static_cast<Fixture*>(context)->glyphs.push_back({c, column, row, style});
            return true;
        }, this);
    }
};

void compare_cpu(const M68kState& a, const M68kState& b, unsigned sample) {
    if (a.pc != b.pc || a.ccr() != b.ccr()) {
        std::fprintf(stderr, "Text sample %u PC/CCR %06x/%02x expected %06x/%02x\n", sample, b.pc, b.ccr(), a.pc, a.ccr());
        throw std::runtime_error("Text continuation or flags differ");
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (a.d[i] == b.d[i] && a.a[i] == b.a[i]) continue;
        std::fprintf(stderr, "Text sample %u D/A%u %08x/%08x expected %08x/%08x\n", sample, i, b.d[i], b.a[i], a.d[i], a.a[i]);
        throw std::runtime_error("Text scratch register differs");
    }
}

void compare(Fixture& original, Fixture& native, unsigned sample) {
    check(original.glyphs == native.glyphs, "Glyph, style or coordinate differs from original");
    const auto old_font = original.ram.peek32(XTR_MENU_TEXT_STYLE), new_font = native.ram.peek32(XTR_MENU_TEXT_STYLE);
    const auto old_pos = original.ram.peek32(XTR_MENU_TEXT_COLUMN), new_pos = native.ram.peek32(XTR_MENU_TEXT_COLUMN);
    if (old_font != new_font || old_pos != new_pos) {
        std::fprintf(stderr, "Text sample %u font %08x, cursor %08x, expected %08x and %08x\n",
                     sample, new_font, new_pos, old_font, old_pos);
        throw std::runtime_error("Text font or cursor differs from original");
    }
}

void verify_lines(Fixture& original, Fixture& native) {
    unsigned sample = 0, glyphs = 0;
    for (const unsigned length : {0, 1, 7, 16, 31, 32, 33, 128}) {
        for (auto* f : {&original, &native}) {
            for (unsigned i = 0; i < length; ++i) f->ram.write8(text + i, static_cast<u8>(32 + (i * 17u + length) % 80));
            f->ram.write8(text + length, 0);
        }
        auto a = original.initialize(xtr::menu_measure_text, sample);
        auto b = native.initialize(xtr::menu_measure_text, sample);
        original.run(a);
        check(xtr::measure_menu_text(b, native.memory), "C text length rejected valid text");
        b.pc = native.runtime.pop32(b);
        compare_cpu(a, b, sample);
        for (unsigned style = 0; style < 5; ++style)
            for (const u16 column : {0, 7, 31, 0xffff}) {
                a = original.initialize(xtr::menu_print_text, sample);
                b = native.initialize(xtr::menu_print_text, sample);
                a.d[0] = b.d[0] = 0x67890000u | column;
                a.d[1] = b.d[1] = 0xacbd0010u + sample % 16;
                a.d[2] = b.d[2] = 0x18fa0000u | style;
                original.run(a);
                check(native.print(b), "C rejected a valid font and line");
                b.pc = native.runtime.pop32(b);
                compare_cpu(a, b, sample);
                compare(original, native, sample++);
                glyphs += static_cast<unsigned>(original.glyphs.size());
            }
    }
    std::printf("%u text cases and %u glyph placements matched with all five styles\n", sample, glyphs);
}

void verify_credits(Fixture& original, Fixture& native) {
    // Two pages with different row origins, followed by the original restart sentinel.
    for (auto* f : {&original, &native}) {
        for (unsigned i = 0; i < 4; ++i) {
            const auto line = text + i * 16u;
            f->ram.write8(line, static_cast<u8>(i));
            f->ram.write8(line + 1, static_cast<u8>('A' + i));
            f->ram.write8(line + 2, ' ');
            f->ram.write8(line + 3, 'Z');
            f->ram.write8(line + 4, 0);
        }
        f->ram.write32(lines, text);
        f->ram.write32(lines + 4, text + 16);
        f->ram.write32(lines + 8, 0);
        f->ram.write32(lines + 12, text + 32);
        f->ram.write32(lines + 16, text + 48);
        f->ram.write32(lines + 20, 0);
        f->ram.write32(script, lines);
        f->ram.write16(script + 4, 10);
        f->ram.write16(script + 6, 250);
        f->ram.write32(script + 8, lines + 12);
        f->ram.write16(script + 12, 15);
        f->ram.write16(script + 14, 25);
        f->ram.write32(script + 16, 0);
        f->ram.write32(title_page, 0);
        f->ram.write32(title_script, script);
    }
    for (unsigned page = 0; page < 3; ++page) {
        original.ram.write16(XTR_MENU_CREDIT_DELAY, 0);
        native.ram.write16(XTR_MENU_CREDIT_DELAY, 0);
        auto a = original.initialize(xtr::menu_credits_entry, page);
        auto b = native.initialize(xtr::menu_credits_entry, page);
        original.run(a);
        unsigned drawn = 0;
        for (;;) {
            const auto credit = xtr_menu_credit_next(native.memory);
            if (credit.stage != XTR_CREDIT_TEXT) {
                check(credit.stage == (page < 2 ? XTR_CREDIT_DELAY : XTR_CREDIT_RESTART), "Credit terminal state differs");
                check(credit.next_script == a.a[0], "Credit script tail differs");
                break;
            }
            check(++drawn <= 2, "Extra line in title credit fixture");
            b.a[0] = credit.line.text;
            b.d[2] = credit.line.style;
            check(xtr::measure_menu_text(b, native.memory), "Invalid title credit text");
            const auto row = native.ram.peek16(XTR_MENU_CREDIT_ROW);
            b.d[1] = row;
            check(native.print(b), "Invalid title credit font");
            native.ram.write16(XTR_MENU_CREDIT_ROW, static_cast<u16>(row + 1u));
        }
        for (unsigned i = 0; i < 14; ++i)
            check(original.ram.peek8(title_script + i) == native.ram.peek8(title_script + i), "Credit cursor or timing differs");
        compare(original, native, page);
    }
    std::printf("Two credit pages and the title script restart matched\n");
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored FrontEnd.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify_lines(original, native);
        verify_credits(original, native);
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
