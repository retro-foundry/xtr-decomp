#include "blocks.hpp"
#include "program_image.hpp"
#include "startup_catalog.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace arecomp;
namespace fs = std::filesystem;
constexpr u32 start = 0x884428, stop = 0x17100, handle = 0x21000, text_base = 0x22000;
using Catalog = std::array<u8, XTR_CATALOG_BYTES>;
using Sources = std::array<std::string, 3>;

void require(bool value, const char* context) {
    if (!value) throw std::runtime_error(context);
}

std::string read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Missing catalogue oracle input: " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
}

XtrCatalogText span(const std::string& text) {
    return {reinterpret_cast<const u8*>(text.data()), text.size()};
}

void copy_table(const GuestMemory& memory, Catalog& into) {
    for (u32 i = 0; i < into.size(); ++i) into[i] = memory.peek8(XTR_CATALOG_BASE + i);
}

void count_sound(Catalog& output) {
    constexpr std::array<u8, 12> sound{'d', 'e', 'f', 'a', 'u', 'l', 't', 0, 'S', 'f', 'x', 0};
    std::copy(sound.begin(), sound.end(), output.begin() + XTR_CATALOG_SOUND_SETS);
    output[XTR_CATALOG_SOUND_COUNT + 1] = 1;
}

struct Oracle {
    GuestMemory memory;
    Runtime runtime{memory, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    M68kState cpu{};
    const Sources& sources;
    unsigned opened = 0, closed = 0, sounds = 0;

    Oracle(const xtr::ProgramImage& image, const Sources& input) : sources(input) {
        memory.set_strict_unmapped(true);
        memory.add_ram(0, 0x200000, RegionKind::Fast);
        memory.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(memory);
        generated::install_blocks(runtime.blocks());
    }

    void run() {
        cpu.pc = start;
        cpu.a[7] = 0x20000;
        runtime.push32(cpu, stop);
        for (unsigned blocks = 0; cpu.pc != stop && blocks < 3000000; ++blocks) {
            // The parser and its line reader execute original instructions.
            // Supply only the three files and the authored sound directory.
            if (cpu.pc == 0x886468) {
                constexpr std::array<u32, 3> names{XTR_CATALOG_BASE, XTR_CATALOG_BASE + 0xc, XTR_CATALOG_BASE + 0x29};
                require(opened == closed && opened < sources.size(), "Unexpected original catalogue open");
                require(cpu.d[1] == names[opened] && cpu.d[2] == 0x3ed, "Unexpected original catalogue open arguments");
                const auto& file = sources[opened++];
                require(memory.load(text_base, span(file).data, file.size()), "Could not supply data to original parser");
                memory.write32(handle, 0);
                memory.write32(handle + 4, text_base);
                memory.write32(handle + 8, static_cast<u32>(file.size()));
                cpu.d[0] = handle;
            } else if (cpu.pc == 0x88646e) {
                require(cpu.d[1] == handle && closed + 1 == opened, "Unexpected original catalogue close");
                ++closed;
                cpu.d[0] = 0;
            } else if (cpu.pc == 0x88593a) {
                constexpr std::array<u8, 12> name{'d', 'e', 'f', 'a', 'u', 'l', 't', 0, 'S', 'f', 'x', 0};
                require(cpu.a[0] == XTR_CATALOG_BASE + XTR_CATALOG_SOUND_SETS && cpu.d[0] == 32,
                        "Unexpected original sound listing arguments");
                require(memory.load(cpu.a[0], name.data(), name.size()), "Could not supply original sound list");
                ++sounds;
                cpu.d[0] = 1;
            } else {
                runtime.step_block(cpu);
                continue;
            }
            cpu.pc = runtime.pop32(cpu);
        }
        require(cpu.pc == stop && cpu.d[0] == 1, "Original parser did not accept fixture");
        require(opened == 3 && closed == 3 && sounds == 1, "Original parser did not finish reading all sources");
    }
};

Catalog verify(const xtr::ProgramImage& image, const Sources& sources, const char* label) {
    Oracle original(image, sources);
    Catalog native{};
    copy_table(original.memory, native);
    require(xtr_catalog_season(native.data(), span(sources[0])), "C rejected the Cup and Season fixture");
    require(xtr_catalog_cars(native.data(), span(sources[1])), "C rejected the car fixture");
    xtr_catalog_modules(native.data(), span(sources[2]));
    count_sound(native);

    original.run();
    for (u32 i = 0; i < native.size(); ++i) {
        const auto expected = original.memory.peek8(XTR_CATALOG_BASE + i);
        if (native[i] == expected) continue;
        std::fprintf(stderr, "%s at %06x expected %02x got %02x\n", label, XTR_CATALOG_BASE + i,
                     expected, native[i]);
        throw std::runtime_error("C catalogue differs from original code");
    }
    std::printf("%s: %zu catalogue bytes matched original code\n", label, native.size());
    return native;
}

void replace(std::string& text, std::string_view before, std::string_view after) {
    const auto at = text.find(before);
    require(at != std::string::npos, "Catalogue edit is not based on the bundled source");
    text.replace(at, before.size(), after);
}

void check_capture(const Catalog& table, const fs::path& path) {
    const auto original = read(path);
    require(original.size() >= table.size(), "Truncated original startup witness");
    require(std::equal(table.begin(), table.end(), reinterpret_cast<const u8*>(original.data())),
            "C catalogue differs from the retained original boot capture");
    std::printf("Retained original boot: %zu catalogue bytes matched\n", table.size());
}

void check_bad_season(std::string text, std::string_view before, std::string_view after) {
    replace(text, before, after);
    Catalog table{};
    require(!xtr_catalog_season(table.data(), span(text)), "C accepted malformed competition data");
}
}

int main(int argc, char** argv) {
    try {
        require(argc == 3 || argc == 4, "Supply FrontEnd.xtrp, asset directory and optional original boot table");
        const auto program = read(argv[1]);
        const xtr::ProgramImage image(std::span(reinterpret_cast<const u8*>(program.data()), program.size()));
        const fs::path misc = fs::path(argv[2]) / "Misc";
        const Sources stock{read(misc / "Season"), read(misc / "CarTypes"), read(misc / "Modules")};
        const auto table = verify(image, stock, "Bundled Cup, Season, vehicle and module data");
        if (argc == 4) check_capture(table, argv[3]);

        auto alternate = stock;
        replace(alternate[0], "TORTOISE_CUP", "GALAXY_CUP");
        replace(alternate[0], "Road_Circuit_1", "Road_Circuit_8");
        replace(alternate[0], "4,5,6,4,5,4,3,4", "4,5,6,4,5,4,3,7");
        replace(alternate[0], "5,4,3,2,5,2,3,4", "5,4,3,2,5,2,3,1");
        replace(alternate[1], "10\t;0-1 Default SkidTend", "70001\t;0-1 Default SkidTend");
        replace(alternate[2], "Mod.BrainForSale", "Mod.Alternate");
        replace(alternate[2], "MODPATTERN      30", "MODPATTERN      86");
        verify(image, alternate, "Edited names, difficulty, wide skid field and module pattern");

        check_bad_season(stock[0], "NOCUPS\t6", "NOCUPS\t13");
        check_bad_season(stock[0], "CUPNUMBER\t1", "CUPNUMBER\t0");
        check_bad_season(stock[0], "CUPRACES\t5", "CUPRACES\t13");
        check_bad_season(stock[0], "RACECUP\t\t1", "RACECUP\t\t7");
        check_bad_season(stock[0], "4,5,6,4,5,4,3,4", "4,5,6,bad,5,4,3,4");
        Catalog truncated{};
        require(!xtr_catalog_cars(truncated.data(), span(stock[1].substr(0, 32))), "C accepted truncated presets");
        std::puts("Six invalid catalogue inputs refused without guest execution");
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
