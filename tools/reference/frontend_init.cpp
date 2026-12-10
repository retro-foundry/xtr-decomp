#include "blocks.hpp"
#include "frontend_init_contract.hpp"
#include "frontend_services.hpp"
#include "program_image.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
using namespace arecomp;
namespace fs = std::filesystem;

std::vector<u8> read_file(const fs::path& path, std::size_t limit) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto bytes = file.tellg();
    if (bytes < 0 || static_cast<std::size_t>(bytes) > limit)
        throw std::runtime_error("Invalid FrontEnd input " + path.string());
    file.seekg(0);
    std::vector<u8> out(static_cast<std::size_t>(bytes));
    if (!file.read(reinterpret_cast<char*>(out.data()), bytes))
        throw std::runtime_error("Unreadable FrontEnd input " + path.string());
    return out;
}

void check_init_state(const M68kState& cpu, const GuestMemory& ram, const fs::path& evidence) {
    constexpr const auto& expected = xtr::frontend_init_registers;
    for (unsigned i = 0; i < 18; ++i) {
        const u32 value = i < 8 ? cpu.d[i] : i < 16 ? cpu.a[i - 8] : i == 16 ? cpu.sr() : cpu.pc;
        if (value != expected[i]) {
            std::fprintf(stderr, "Register %u at init stop expected $%08x, got $%08x\n",
                         i, expected[i], value);
            throw FatalError{"FrontEnd initialization register mismatch", cpu.pc};
        }
    }
    std::size_t compared = 0;
    for (const auto& witness : xtr::frontend_init_data) {
        const auto reference = read_file(evidence / witness.name, witness.size);
        if (reference.size() != witness.size)
            throw std::runtime_error("Unexpected FrontEnd witness size");
        for (std::size_t i = 0; i < witness.size; ++i) {
            const auto addr = witness.address + static_cast<u32>(i);
            const auto actual = ram.peek8(addr);
            if (reference[i] != actual) {
                std::fprintf(stderr, "%s at $%08x expected $%02x, got $%02x\n",
                             witness.name, addr, unsigned(reference[i]), unsigned(actual));
                throw FatalError{"FrontEnd initialization data mismatch", addr};
            }
        }
        compared += reference.size();
    }
    std::printf("Matched all 18 registers and %zu original settings/menu data bytes.\n", compared);
}
}

int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        std::fputs("Usage: xtr_frontend_init FrontEnd.xtrp ASSET_DIR [ORIGINAL_WITNESS_DIR]\n", stderr);
        return 2;
    }
    try {
        const auto bytes = read_file(argv[1], 0xa00000);
        const xtr::ProgramImage program(bytes);
        constexpr const auto& initial = xtr::frontend_initial_registers;
        constexpr u32 stop = xtr::frontend_init_registers[17];
        if (program.entry() != initial[17] || program.hunk_count() != 17)
            throw std::runtime_error("Expected the original XTR FrontEnd layout");
        GuestMemory ram{0xffffffff};
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x200000, 0x800000, RegionKind::Fast);
        program.install(ram);
        Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
        xtr::FrontendServices services(runtime, argv[2], argc == 4 ?
            std::span<const u16>(xtr::frontend_entropy_words) : std::span<const u16>{});
        generated::install_blocks(runtime.blocks());
        M68kState cpu{};
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = initial[i];
            cpu.a[i] = initial[i + 8];
        }
        cpu.set_sr(static_cast<u16>(initial[16]));
        cpu.pc = program.entry();
        for (unsigned instructions = 0; cpu.pc != stop; ++instructions) {
            if (instructions == 2000000)
                throw FatalError{"instruction budget while initializing FrontEnd", cpu.pc};
            if (!services.handle(cpu))
                runtime.step_block(cpu);
        }
        if (runtime.stats().interpreter_fallbacks)
            throw FatalError{"FrontEnd initialization unexpectedly fell back", cpu.pc};
        if (!services.matched_entropy())
            throw FatalError{"FrontEnd did not consume the original entropy witness", cpu.pc};
        if (argc == 4) check_init_state(cpu, ram, argv[3]);
        std::printf("Initialized original FrontEnd settings, cups, seasons and startup assets, "
                    "%llu translated blocks, %u native service calls, 0 interpreter fallbacks.\n",
                    static_cast<unsigned long long>(runtime.stats().blocks_executed), services.calls());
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
