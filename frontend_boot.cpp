#include "blocks.hpp"
#include "boot_fixture.hpp"
#include "program_image.hpp"

#include "amiga_recomp/semantics.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string_view>

namespace {
using namespace arecomp;

constexpr u32 exec_base = 0x86a000;
constexpr u32 racing_library_base = 0x86a066;
constexpr u32 allocator_vector = exec_base - 0xc6;

void boot_service(Runtime& runtime, M68kState& cpu) {
    switch (cpu.pc) {
    case 0x9fb2d0: // No Takeover.library was opened by the original WHDLoad startup.
        cpu.d[0] = 0;
        break;
    case 0x9fb956: {
        // This patched OpenLibrary has one role within the qualified prefix.
        // Install the host racing-library token, not a Kickstart library.
        constexpr std::string_view name = "XTremeRacing.library";
        if (cpu.d[0] != 0)
            throw FatalError{"unexpected XTR library version", cpu.pc};
        for (std::size_t i = 0; i < name.size(); ++i)
            if (runtime.read8(cpu.a[1] + static_cast<u32>(i)) != name[i])
                throw FatalError{"unexpected XTR library name", cpu.a[1]};
        if (runtime.read8(cpu.a[1] + static_cast<u32>(name.size())))
            throw FatalError{"unterminated XTR library name", cpu.a[1]};
        cpu.d[0] = racing_library_base;
        break;
    }
    default:
        runtime.step_block(cpu);
        return;
    }
    sem::logic_flags32(cpu, cpu.d[0]);
    cpu.pc = runtime.pop32(cpu);
}

bool matches(const M68kState& cpu, const u32 (&expected)[18]) {
    for (unsigned i = 0; i < 8; ++i)
        if (cpu.d[i] != expected[i] || cpu.a[i] != expected[i + 8])
            return false;
    return cpu.sr() == expected[16] && cpu.pc == expected[17];
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("Usage: xtr_frontend_boot FrontEnd.xtrp\n", stderr);
        return 2;
    }
    try {
        std::ifstream input(argv[1], std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (size <= 0 || size > 0xa00000)
            throw std::runtime_error("Invalid FrontEnd file size");
        input.seekg(0);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>(input), {}};
        xtr::ProgramImage program(bytes);
        if (program.entry() != 0x86c008 || program.hunk_count() != 17)
            throw std::runtime_error("Expected the original XTR FrontEnd layout");
        GuestMemory ram{0xffffffff};
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x200000, 0x800000, RegionKind::Fast);
        program.install(ram);
        program.verify(ram);
        ram.write32(4, exec_base);
        Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
        generated::install_blocks(runtime.blocks());
        M68kState cpu{};
        const auto& initial = xtr_frontend_oracle[0];
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = initial[i];
            cpu.a[i] = initial[i + 8];
        }
        cpu.set_sr(static_cast<u16>(initial[16]));
        cpu.pc = program.entry();
        unsigned checked = 0;
        for (const auto& expected : xtr_frontend_oracle) {
            if (!matches(cpu, expected))
                throw FatalError{"FrontEnd boot diverged from the original instruction boundary", cpu.pc};
            ++checked;
            if (cpu.pc == allocator_vector)
                break;
            boot_service(runtime, cpu);
        }
        if (cpu.pc != allocator_vector || runtime.stats().interpreter_fallbacks != 0 ||
            ram.read32(0x8785ec) != initial[15] || ram.read32(0x87b770) != initial[15] ||
            ram.read32(0x8785d8) != exec_base || ram.read32(0x8785d0) != racing_library_base)
            throw FatalError{"FrontEnd did not reach the verified allocation boundary", cpu.pc};
        std::printf("Cold FrontEnd matched %u boundaries, %llu translated blocks, "
                    "0 interpreter fallbacks. Next request AllocMem $%x flags $%x.\n",
                    checked, static_cast<unsigned long long>(runtime.stats().blocks_executed),
                    cpu.d[0], cpu.d[1]);
        return 0;
    } catch (const FatalError& error) {
        std::fprintf(stderr, "%s at $%08x\n", error.reason, error.address);
    } catch (const GuestFault& fault) {
        std::fprintf(stderr, "Unexpected guest memory access at $%08x\n", fault.address);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
