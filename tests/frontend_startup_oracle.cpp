#include "blocks.hpp"
#include "frontend_startup.h"
#include "program_image.hpp"
#include "recomp/frontend_init_contract.hpp"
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
constexpr u32 stop = 0x17100, table_random = 0x87bfd0;
constexpr u32 exec = 0x16000, library = 0x17000;

struct Setting {
    const char* name;
    const char* witness;
    u32 address, size;
};

constexpr std::array<Setting, 5> settings{{
    {".preferences", "init-preferences.bin", XTR_BOOT_PREFERENCES, 106},
    {".extendedprefs", "init-extendedprefs.bin", XTR_BOOT_EXTENDED_PREFS, 106},
    {".scrprefs", "init-scrprefs.bin", XTR_BOOT_DISPLAY_PREFS, 1024},
    {".controls", "init-controls.bin", XTR_BOOT_INPUT_MAP, 56},
    {".laptimes", "init-laptimes.bin", XTR_BOOT_LAP_RECORDS, 9728},
}};
using Settings = std::array<std::vector<u8>, settings.size()>;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::vector<u8> read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Missing FrontEnd startup input " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
}

struct Fixture {
    GuestMemory ram;
    Runtime rt{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrMenuMemory memory{&ram, [](void* context, u32 address, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(context);
        auto* p = ram.host_ptr(address);
        require(p && ram.host_ptr(address + size - 1) == p + size - 1, "Invalid FrontEnd startup span");
        return p;
    }};
    M68kState cpu{};
    const Settings& files;
    std::array<u16, 4> words{};
    unsigned calls{}, draws{};

    Fixture(const xtr::ProgramImage& image, const Settings& files, bool original) : files(files) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        ram.write32(4, exec);
        ram.write32(0x8785d0, library);
        std::copy(std::begin(xtr::frontend_entropy_words), std::end(xtr::frontend_entropy_words), words.begin());
        if (original) generated::install_blocks(rt.blocks());
    }

    static u16 entropy(void* context) {
        auto& f = *static_cast<Fixture*>(context);
        require(f.draws < f.words.size(), "Unexpected startup entropy request");
        return f.words[f.draws++];
    }

    static bool read_setting(void* context, const char* name, u8* dest, u32 bytes) {
        auto& f = *static_cast<Fixture*>(context);
        require(f.calls < settings.size(), "Unexpected startup file request");
        const auto i = f.calls++;
        const auto& s = settings[i];
        require(std::string_view(name) == s.name && bytes == s.size && dest == f.ram.host_ptr(s.address),
                "Startup file order or destination differs");
        if (f.files[i].empty()) return false;
        require(f.files[i].size() == bytes, "Malformed oracle settings file");
        std::copy(f.files[i].begin(), f.files[i].end(), dest);
        return true;
    }

    void run(u32 entry, u32 d0 = 0) {
        cpu = {};
        cpu.pc = entry;
        cpu.a[7] = 0x20000;
        cpu.a[6] = 0xdff000;
        cpu.d[0] = d0;
        rt.push32(cpu, stop);
        for (unsigned n = 0; n < 3000; ++n) {
            switch (cpu.pc) {
            case stop: return;
            case 0x87bfb0:
                cpu.d[1] = entropy(this);
                cpu.pc = 0x87bfb6;
                continue;
            case library - 0x36: {
                const char* name = reinterpret_cast<const char*>(ram.host_ptr(cpu.a[0]));
                require(name && calls < settings.size(), "Original startup file pointer is invalid");
                cpu.d[0] = read_setting(this, name, ram.host_ptr(cpu.a[1]), settings[calls].size) ? 0 : 1;
                break;
            }
            case 0x86f61c: cpu.pc = 0x86f630; continue; // The beam wait is outside the C state check.
            case 0x86f63c: cpu.pc = 0x86f650; continue;
            case 0x86e2be: cpu.pc = 0x86e2d2; continue;
            case 0x86c65a: case 0x86c674: case 0x86f42a: case 0x86f4ea: case 0x86d246:
            case 0x87b6e2: case 0x86e486: case 0x86f2ea: case 0x87452e: case 0x874582:
            case exec - 0x27c: case library - 0x4e:
                break;
            default: rt.step_block(cpu); continue;
            }
            cpu.pc = rt.pop32(cpu);
        }
        throw std::runtime_error("Original FrontEnd startup routine did not return");
    }
};

void compare(const Fixture& original, const Fixture& native, u32 address, u32 size) {
    for (u32 i = 0; i < size; ++i) {
        const auto old = original.ram.peek8(address + i);
        const auto now = native.ram.peek8(address + i);
        if (old == now) continue;
        std::fprintf(stderr, "FrontEnd startup differs at %06x: expected %02x, got %02x\n", address + i, old, now);
        throw std::runtime_error("Original FrontEnd state differs");
    }
}

void preferences(const xtr::ProgramImage& image, const Settings& files, fs::path capture = {}) {
    Fixture original(image, files, true), native(image, files, false);
    original.run(0x86d96a);
    xtr_default_preferences(native.memory, Fixture::entropy, &native);
    compare(original, native, XTR_BOOT_PREFERENCES, 212);
    original.run(0x86d0c4);
    xtr_load_preferences(native.memory, Fixture::read_setting, Fixture::entropy, &native);
    require(original.draws == 4 && native.draws == 4 && original.calls == 5 && native.calls == 5,
            "Wrong startup file and seed call counts");
    for (const auto& s : settings) {
        compare(original, native, s.address, s.size);
        if (!capture.empty()) {
            const auto bytes = read(capture / s.witness);
            require(bytes.size() == s.size && std::equal(bytes.begin(), bytes.end(), native.ram.host_ptr(s.address)),
                    "Startup C settings differ from the retained Amiga capture");
        }
    }
    compare(original, native, table_random, 2);
}

void randoms(Fixture& original, Fixture& native) {
    unsigned checks = 0;
    for (u16 state : {0, 0x1234, 0xff00, 0xffff}) for (u16 sample : {0, 1, 0xbbcc, 0xffff})
        for (u16 limit : {1, 2, 0x100, 0xfffe, 0xffff}) {
            original.draws = 0;
            original.words[0] = sample;
            original.ram.write16(table_random, state);
            native.ram.write16(table_random, state);
            original.run(0x87bfaa, 0x12340000u | limit);
            const auto draw = xtr_frontend_random(native.memory, sample, limit);
            require(original.cpu.d[0] == (0x12340000u | draw.value) && original.cpu.x == draw.carry,
                    "Original bounded FrontEnd random draw or carry differs");
            compare(original, native, table_random, 2);
            ++checks;
        }
    std::printf("%u FrontEnd random draws matched original code\n", checks);
}

void menus(Fixture& original, Fixture& native) {
    for (const auto [seasons, cups] : std::array<std::array<u16, 2>, 3>{{{1, 1}, {2, 6}, {5, 11}}}) {
        for (auto* f : {&original, &native}) {
            f->ram.write16(XTR_CATALOG_BASE + 0x52, seasons);
            f->ram.write16(XTR_CATALOG_BASE + 0x54, cups);
            for (u32 i = 0; i < seasons; ++i) {
                const std::string name = "SEASON " + std::to_string(i + 1);
                require(f->ram.load(XTR_CATALOG_BASE + XTR_CATALOG_SEASONS + i * XTR_CATALOG_SEASON_BYTES,
                    reinterpret_cast<const u8*>(name.c_str()), name.size() + 1), "Invalid Season label fixture");
            }
            for (u32 i = 0; i < cups; ++i) {
                const std::string name = "CUP " + std::to_string(i + 1);
                require(f->ram.load(XTR_CATALOG_BASE + XTR_CATALOG_CUPS + i * XTR_CATALOG_CUP_BYTES,
                    reinterpret_cast<const u8*>(name.c_str()), name.size() + 1), "Invalid Cup label fixture");
            }
        }
        original.run(0x86e1b8);
        require(xtr_build_competition_menus(native.memory), "C rejected competition menu fixture");
        compare(original, native, 0x876c7c, 0x8773e4 - 0x876c7c);
    }
    for (auto* f : {&original, &native}) {
        f->ram.write32(0x878b32, 0xffffffff);
        f->ram.write32(0x878b36, 0xffffffff);
        f->ram.write8(0x8768d0, 0);
    }
    original.run(0x86df3a);
    xtr_clear_menu_input(native.memory);
    compare(original, native, 0x878b32, 8);
    compare(original, native, 0x8768c8, 9);

    original.run(0x86f5b2);
    xtr_begin_title_screen(native.memory);
    compare(original, native, 0x8773e4, 15);
    compare(original, native, 0x876418, 4);
    original.run(0x86f63c);
    xtr_finish_title_screen(native.memory);
    compare(original, native, 0x876418, 4);
    compare(original, native, 0x876894, 2);
    compare(original, native, 0x87645a, 4);
    compare(original, native, 0x8768c7, 1);
    original.run(0x86e272);
    xtr_main_menu_ready(native.memory);
    compare(original, native, 0x876418, 4);
    compare(original, native, 0x876a7a, 1);
    std::puts("Three competition menu layouts, input reset and title/menu entry matched original code");
}
}

int main(int argc, char** argv) {
    try {
        require(argc == 3 || argc == 4, "Supply FrontEnd.xtrp, assets and optional original startup witness");
        const auto bytes = read(argv[1]);
        const xtr::ProgramImage image(bytes);
        Settings bundled{};
        for (unsigned i = 0; i < settings.size(); ++i) bundled[i] = read(fs::path(argv[2]) / settings[i].name);
        preferences(image, bundled, argc == 4 ? fs::path(argv[3]) : fs::path{});
        Settings saved = bundled;
        for (unsigned i = 0; i < saved.size(); ++i)
            for (size_t j = 0; j < saved[i].size(); ++j) saved[i][j] = static_cast<u8>(i * 117 + j * 19);
        preferences(image, saved);
        preferences(image, Settings{});
        std::puts("Bundled, edited and missing settings matched original bootstrap");
        Fixture original(image, bundled, true), native(image, bundled, false);
        randoms(original, native);
        menus(original, native);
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
