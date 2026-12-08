// Execute verified one-instruction 68020 blocks in the host's own runtime.
#pragma once

#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "amiga_recomp/decoder.hpp"
#include "amiga_recomp/runtime.hpp"

namespace arecomp {

class StaticCpu68020 {
public:
    using Install = void (*)(StaticCpu68020&);

    StaticCpu68020(Runtime& runtime, Install install) : runtime_(runtime) {
        if (!runtime.memory().strict_unmapped())
            throw std::runtime_error("Static CPU requires strict unmapped memory");
        install(*this);
    }

    StaticCpu68020(StaticCpu68020&& other) noexcept
        : runtime_(other.runtime_), code_(std::move(other.code_)), executed_(other.executed_) {
        other.recent_page_ = nullptr;
        other.recent_page_index_ = kNoPage;
    }

    // Witness storage must outlive this host.
    void add(GuestAddr address, BlockFn block, std::string_view witness) {
        if (!block || (address & 1) || witness.size() < 2 || witness.size() > 10 || (witness.size() & 1))
            throw std::runtime_error("Invalid 68020 block witness at " + std::to_string(address));
        const auto* bytes = reinterpret_cast<const u8*>(witness.data());
        const auto decoded = decode_buffer(bytes, witness.size(), address, address, DecodeCpu::M68020);
        if (!decoded.valid() || decoded.length != witness.size())
            throw std::runtime_error("Invalid 68020 opcode witness at " + std::to_string(address));
        const auto page = address >> GuestMemory::kPageBits;
        if (page >= code_.size()) code_.resize(page + 1);
        if (!code_[page]) code_[page] = std::make_unique<CodePage>();
        auto& slot = (*code_[page])[word_offset(address)];
        if (slot.block)
            throw std::runtime_error("Duplicate 68020 instruction witness at " + std::to_string(address));
        slot = {block, witness};
    }

    void verify_block_length(GuestAddr address, u32 size) const {
        const auto* instruction = lookup(address);
        if (!instruction || instruction->witness.size() != size)
            throw std::runtime_error("68020 block length differs from its witness at " + std::to_string(address));
    }

    bool step(M68kState& cpu) {
        return step_with_interrupt_sample(cpu, [&]() -> u8 {
            const auto* hardware = runtime_.hardware();
            return hardware ? hardware->pending_interrupt_level() : 0;
        });
    }

    // Use the level sampled from the attached hardware at this instruction boundary.
    bool step(M68kState& cpu, u8 pending_level) {
        return step_with_interrupt_sample(cpu, [pending_level] { return pending_level; });
    }

    [[nodiscard]] u64 executed() const { return executed_; }

private:
    template <typename SampleInterrupt>
    bool step_with_interrupt_sample(M68kState& cpu, SampleInterrupt sample_interrupt) {
        const auto pc = cpu.pc;
        try {
            if (cpu.halted || cpu.stopped || cpu.t1)
                throw FatalError{"unsupported static 68020 CPU state", pc};
            const auto pending_level = sample_interrupt();
            if (pending_level == 7 || pending_level > cpu.int_mask)
                throw FatalError{"untimed 68020 host cannot deliver an interrupt", pc};
            const auto* instruction = lookup_step(pc);
            if (!instruction || !instruction->block)
                throw FatalError{"no translated instruction at current PC", pc};
            const auto& [block, witness] = *instruction;
            const auto size = static_cast<u32>(witness.size());
            const auto& memory = runtime_.memory();
            if (const auto* live = memory.instruction_bytes(pc, size)) {
                if (!matches(live, witness.data(), size))
                    throw FatalError{"live instruction bytes differ from translated image", pc};
            } else {
                for (u32 i = 0; i < size; ++i) {
                    u8 byte;
                    if (!memory.inspect_instruction_byte(pc + i, byte) ||
                        byte != static_cast<u8>(witness[i]))
                        throw FatalError{"live instruction bytes differ from translated image", pc};
                }
            }
            const auto cycles = cpu.cycles;
            cpu.pc = block(cpu, runtime_) & runtime_.address_mask();
            if (cpu.halted || cpu.cycles != cycles)
                throw FatalError{"static 68020 block halted or charged cycles", pc};
            ++executed_;
            return true;
        } catch (...) {
            cpu.halted = true;
            throw;
        }
    }

    struct Instruction {
        BlockFn block = nullptr;
        std::string_view witness;
    };
    using CodePage = std::array<Instruction, GuestMemory::kPageSize / 2>;

    static u32 word_offset(GuestAddr address) {
        return (address & GuestMemory::kPageMask) >> 1;
    }
    const Instruction* lookup(GuestAddr address) const {
        const auto page = address >> GuestMemory::kPageBits;
        if ((address & 1) || page >= code_.size() || !code_[page]) return nullptr;
        return &(*code_[page])[word_offset(address)];
    }
    const Instruction* lookup_step(GuestAddr address) {
        if (address & 1) return nullptr;
        const auto page = address >> GuestMemory::kPageBits;
        if (page != recent_page_index_) {
            if (page >= code_.size() || !code_[page]) return nullptr;
            // The page's own allocation stays put if the dispatch vector grows.
            recent_page_ = code_[page].get();
            recent_page_index_ = page;
        }
        return &(*recent_page_)[word_offset(address)];
    }
    template <typename Word>
    static bool equal_word(const u8* live, const char* witness) {
        // Instruction and witness data can be unaligned on the host.
        Word a, b;
        std::memcpy(&a, live, sizeof(a));
        std::memcpy(&b, witness, sizeof(b));
        return a == b;
    }
    static bool matches(const u8* live, const char* witness, u32 size) {
        switch (size) {
            case 2: return equal_word<u16>(live, witness);
            case 4: return equal_word<u32>(live, witness);
            case 6: return equal_word<u32>(live, witness) && equal_word<u16>(live + 4, witness + 4);
            case 8: return equal_word<u64>(live, witness);
            case 10: return equal_word<u64>(live, witness) && equal_word<u16>(live + 8, witness + 8);
            default: return false;
        }
    }
    Runtime& runtime_;
    std::vector<std::unique_ptr<CodePage>> code_;
    u64 executed_ = 0;
    static constexpr u32 kNoPage = static_cast<u32>(-1);
    const CodePage* recent_page_ = nullptr;
    u32 recent_page_index_ = kNoPage;
};
} // namespace arecomp
