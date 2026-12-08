#include "analyzer.hpp"

#include <algorithm>
#include <string_view>

namespace arecomp {

bool AnalysisResult::has_errors() const {
    for (const Diagnostic& d : diagnostics)
        if (d.severity == Severity::Error) return true;
    return false;
}

u32 AnalysisResult::byte_coverage() const {
    u32 total = 0;
    for (const auto& [start, block] : blocks) total += block.end - block.start;
    for (const auto& block : witnessed_blocks) total += block.end - block.start;
    return total;
}

std::vector<const BasicBlock*> AnalysisResult::ordered_blocks() const {
    std::vector<const BasicBlock*> ordered;
    ordered.reserve(blocks.size() + witnessed_blocks.size());
    for (const auto& [address, block] : blocks) ordered.push_back(&block);
    for (const auto& block : witnessed_blocks) ordered.push_back(&block);
    if (!witnessed_blocks.empty()) {
        std::sort(ordered.begin(), ordered.end(), [](const BasicBlock* a, const BasicBlock* b) {
            return a->start != b->start ? a->start < b->start : a->variant < b->variant;
        });
    }
    return ordered;
}

DecodedInstruction Analyzer::decode_at(u32 address) const {
    for (const PatchSpec& patch : manifest_.patches) {
        if (patch.address != address) continue;
        // A manifest patch replaces the instruction before translation, so the
        // generated code contains the patch rather than a runtime test
        // (AMIGA_RECOMP.md 32.2).
        DecodedInstruction nop;
        nop.pc = address;
        nop.opcode = 0x4e71;
        nop.mnemonic = Mnemonic::Nop;
        nop.length = 2;
        nop.base_cycles = 4;
        nop.flags = INSN_VALID;
        return nop;
    }
    const Decoder decoder(&Image::fetch, const_cast<Image*>(&image_), cpu_);
    return decoder.decode(address);
}

bool Analyzer::code_at(u32 address) const {
    // Bank permissions are explicit metadata. Legacy Hunk CODE/DATA headers
    // alone do not overrule evidence-backed code ranges in existing manifests.
    return manifest_.snapshot_banks.empty() ? image_.contains(address) : image_.executable_at(address);
}

void Analyzer::add_leader(u32 address, AnalysisResult& result,
                          std::vector<u32>& worklist) {
    address &= 0x00ffffffu;
    if (!manifest_.in_code_range(address)) return;
    if (!code_at(address)) return;
    if (result.leaders.insert(address).second) worklist.push_back(address);
}

void Analyzer::add_control_targets(const DecodedInstruction& insn, AnalysisResult& result,
                                   std::vector<u32>& worklist) {
    if (insn.flags & INSN_INDIRECT) {
        bool resolved = false;
        for (const IndirectTargetSpec& spec : manifest_.indirect_targets) {
            if (spec.site != insn.pc) continue;
            resolved = true;
            for (u32 target : spec.targets) add_leader(target, result, worklist);
        }
        // A register jump or call needs evidence for its target. A return uses the stack.
        if (!resolved && !(insn.flags & INSN_RETURN))
            result.unresolved_indirect_sites.push_back(insn.pc);
    } else if (insn.target != 0 || insn.mnemonic == Mnemonic::Bra) {
        add_leader(insn.target, result, worklist);
        if (insn.flags & INSN_CALL) result.call_targets.insert(insn.target);
    }

    const bool continues = (insn.flags & (INSN_CALL | INSN_CONDITIONAL)) != 0 ||
                           insn.mnemonic == Mnemonic::Trap || insn.mnemonic == Mnemonic::Stop;
    if (continues) add_leader(insn.next_pc(), result, worklist);
}

void Analyzer::add_witnesses(AnalysisResult& result, std::vector<u32>& worklist) {
    if (manifest_.code_witnesses.empty()) return;
    if (cpu_ != DecodeCpu::M68000) {
        result.diagnostics.push_back({Severity::Error, 0, "[[code.witness]] requires 68000 discovery"});
        return;
    }

    struct Witness {
        u32 address;
        std::string_view bytes;
    };
    const auto fetch = [](void* context, u32 address) -> u16 {
        const auto& witness = *static_cast<const Witness*>(context);
        const u32 offset = address - witness.address;
        if (offset >= witness.bytes.size() || witness.bytes.size() - offset < 2) return 0xffff;
        return static_cast<u16>((static_cast<u8>(witness.bytes[offset]) << 8) |
                                static_cast<u8>(witness.bytes[offset + 1]));
    };

    for (const auto& [address, variants] : manifest_.code_witnesses) result.leaders.insert(address);
    for (const auto& [address, variants] : manifest_.code_witnesses) {
        u32 variant = 0;
        for (const auto& bytes : variants) {
            Witness witness{address, bytes};
            const auto insn = Decoder(fetch, &witness, cpu_).decode(address);
            if (!insn.valid() || insn.length != bytes.size()) {
                result.diagnostics.push_back({Severity::Error, address,
                    "[[code.witness]] must decode to exactly one supported 68000 instruction"});
                continue;
            }
            BasicBlock block;
            block.start = address;
            block.end = insn.next_pc();
            block.variant = ++variant;
            block.instructions.push_back(insn);
            block.expected_bytes = bytes;
            result.witnessed_blocks.push_back(std::move(block));
            ++result.instruction_count;
            for (u32 byte = address; byte < insn.next_pc(); ++byte) witnessed_bytes_.insert(byte);

            if (insn.flags & INSN_ENDS_BLOCK) add_control_targets(insn, result, worklist);
            else add_leader(insn.next_pc(), result, worklist);
        }
    }
}

void Analyzer::discover(u32 start, AnalysisResult& result, std::set<u32>& visited) {
    u32 address = start;
    std::vector<u32> worklist;

    for (;;) {
        if (manifest_.code_witnesses.contains(address)) break;
        if (!code_at(address)) {
            result.diagnostics.push_back(
                {Severity::Warning, address,
                 "control flow leaves the executable image; declare the target range "
                 "or add an indirect_target entry"});
            break;
        }
        if (!manifest_.in_code_range(address)) {
            result.diagnostics.push_back(
                {Severity::Warning, address,
                 "control flow leaves the declared code ranges"});
            break;
        }
        if (address & 1) {
            result.diagnostics.push_back(
                {Severity::Error, address, "odd instruction address"});
            break;
        }
        if (!visited.insert(address).second) break;   // already walked from here

        const DecodedInstruction insn = decode_at(address);
        const auto overlap = witnessed_bytes_.lower_bound(address);
        if (overlap != witnessed_bytes_.end() && *overlap < insn.next_pc()) {
            result.diagnostics.push_back({Severity::Error, address,
                "static instruction overlaps bytes reserved by [[code.witness]]"});
            break;
        }
        const auto* copy = manifest_.code_copy_at(address);
        bool owned_bytes = true;
        for (u32 i = 0; i < insn.length; ++i) {
            if (!code_at(address + i) || manifest_.code_copy_at(address + i) != copy) {
                owned_bytes = false;
                break;
            }
        }
        if (!owned_bytes) {
            result.diagnostics.push_back({Severity::Error, address,
                "instruction crosses an executable image boundary"});
            break;
        }
        decoded_[address] = insn;
        ++result.instruction_count;

        if (!insn.valid()) {
            ++result.illegal_count;
            result.diagnostics.push_back(
                {Severity::Warning, address,
                 "undecodable opcode $" + [&] {
                     char buf[8];
                     std::snprintf(buf, sizeof buf, "%04x", insn.opcode);
                     return std::string(buf);
                 }() + "; discovery stops here (this is usually data reached by "
                       "mistake, or an unresolved indirect branch)"});
            break;
        }

        // A transfer of control ends the block.
        if (insn.flags & INSN_ENDS_BLOCK) {
            add_control_targets(insn, result, worklist);
            break;
        }

        address = insn.next_pc();
    }

    for (u32 leader : worklist) discover(leader, result, visited);
}

AnalysisResult Analyzer::run() {
    decoded_.clear();
    witnessed_bytes_.clear();
    AnalysisResult result;
    result.decoder_cpu = cpu_;
    result.granularity = granularity_;
    std::set<u32> visited;
    std::vector<u32> seeds;

    result.leaders.insert(image_.entry() ? image_.entry() : manifest_.cpu.entry);
    for (u32 address : manifest_.extra_entry_points) result.leaders.insert(address);
    // A hook forces a block boundary so the dispatcher can intercept there
    // (AMIGA_RECOMP.md 8.1, 35).
    for (const HookSpec& hook : manifest_.hooks) result.leaders.insert(hook.address);
    // The capture trigger is a hook too. Without a boundary here the hook is
    // installed but never fires, because the dispatcher only consults hooks at
    // block entry.
    if (manifest_.capture.enabled && manifest_.capture.trigger != 0)
        result.leaders.insert(manifest_.capture.trigger);
    // Declared indirect targets are entry points in their own right.
    for (const IndirectTargetSpec& spec : manifest_.indirect_targets)
        for (u32 target : spec.targets) result.leaders.insert(target);

    seeds.assign(result.leaders.begin(), result.leaders.end());
    add_witnesses(result, seeds);
    for (u32 seed : seeds) discover(seed, result, visited);
    // Check copied code one instruction at a time. A store from a matching
    // instruction may change the next instruction before it executes.
    if (granularity_ == BlockGranularity::Instruction || !manifest_.code_copies.empty())
        for (const auto& [address, instruction] : decoded_)
            if (granularity_ == BlockGranularity::Instruction || manifest_.code_copy_at(address))
                result.leaders.insert(address);

    // Build blocks from the leader set. A leader in the middle of a previously
    // walked run splits it, which is how a branch into straight-line code is
    // handled without a separate splitting pass.
    for (u32 leader : result.leaders) {
        if (decoded_.find(leader) == decoded_.end()) continue;

        BasicBlock block;
        block.start = leader;
        u32 address = leader;
        for (;;) {
            auto it = decoded_.find(address);
            if (it == decoded_.end()) break;
            const DecodedInstruction& insn = it->second;
            block.instructions.push_back(insn);
            address = insn.next_pc();

            if (insn.flags & INSN_ENDS_BLOCK) {
                if (insn.flags & INSN_INDIRECT) block.ends_indirect = true;
                if (!(insn.flags & INSN_INDIRECT) && insn.target != 0)
                    block.successors.push_back(insn.target);
                if ((insn.flags & (INSN_CALL | INSN_CONDITIONAL)) != 0)
                    block.successors.push_back(insn.next_pc());
                break;
            }
            if (!insn.valid()) break;
            if (result.leaders.count(address) != 0) {
                // Ran into the next block: fall through to it explicitly.
                block.falls_through = true;
                block.successors.push_back(address);
                break;
            }
        }
        block.end = address;
        if (manifest_.code_copy_at(leader)) {
            for (u32 pc = leader; pc < block.end; pc += 2) {
                const u16 word = Image::fetch(const_cast<Image*>(&image_), pc);
                block.expected_bytes.push_back(static_cast<char>(word >> 8));
                block.expected_bytes.push_back(static_cast<char>(word & 0xff));
            }
        }
        if (!block.instructions.empty()) result.blocks[leader] = std::move(block);
    }

    std::sort(result.unresolved_indirect_sites.begin(),
              result.unresolved_indirect_sites.end());
    result.unresolved_indirect_sites.erase(
        std::unique(result.unresolved_indirect_sites.begin(),
                    result.unresolved_indirect_sites.end()),
        result.unresolved_indirect_sites.end());

    return result;
}

} // namespace arecomp
