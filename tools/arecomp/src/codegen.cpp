#include "codegen.hpp"

#include "amiga_recomp/exceptions.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>

namespace arecomp {

namespace {

std::string hex(u32 value) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "0x%08xu", value);
    return buf;
}

std::string hex16(u32 value) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%04xu", value & 0xffff);
    return buf;
}

// The width suffix on the shared semantic helpers.
const char* width(Size size) {
    switch (size) {
    case Size::Byte: return "8";
    case Size::Word: return "16";
    default: return "32";
    }
}

const char* cast_type(Size size) {
    switch (size) {
    case Size::Byte: return "uint8_t";
    case Size::Word: return "uint16_t";
    default: return "uint32_t";
    }
}

const char* read_fn(Size size) {
    switch (size) {
    case Size::Byte: return "rt.read8";
    case Size::Word: return "rt.read16";
    default: return "rt.read32";
    }
}

const char* write_fn(Size size) {
    switch (size) {
    case Size::Byte: return "rt.write8";
    case Size::Word: return "rt.write16";
    default: return "rt.write32";
    }
}

std::string reg_name(const Operand& op) {
    return (op.kind == EAKind::AddrReg ? "cpu.a[" : "cpu.d[") +
           std::to_string(op.reg) + "]";
}

// The 68000 moves A7 by two for byte accesses so the stack stays word aligned.
u32 pointer_step(const Operand& op, Size size) {
    if (size == Size::Byte && op.reg == 7) return 2;
    return size_bytes(size);
}

std::string index_expr(const IndexSpec& index) {
    if (index.index_suppressed) return "0u";
    const std::string reg =
        (index.address ? "cpu.a[" : "cpu.d[") + std::to_string(index.reg) + "]";
    const std::string value = index.long_size ? reg : "sign_extend_16((uint16_t)" + reg + ")";
    return index.scale == 1 ? value : "(" + value + " * " + std::to_string(index.scale) + "u)";
}

std::string indexed_address(const Operand& op) {
    const auto displacement = static_cast<u32>(op.displacement);
    const std::string base = op.index.base_suppressed ? hex(displacement) :
        op.kind == EAKind::PcIndex ? hex(op.value + displacement) :
        "cpu.a[" + std::to_string(op.reg) + "] + " + hex(displacement);
    const std::string address = base + " + " + index_expr(op.index);
    return op.index.preindexed_indirect ? "read_ram32_68020(rt, " + address + ")" : "(" + address + ")";
}

std::string bit_field_operand(u8 value, bool from_register) {
    return from_register ? "cpu.d[" + std::to_string(value) + "]" : std::to_string(value) + "u";
}

// Declares `name` as the guest address this operand denotes, applying the
// register side effects of the mode exactly once.
std::string ea_setup(const Operand& op, Size size, const std::string& name) {
    const std::string a = "cpu.a[" + std::to_string(op.reg) + "]";
    switch (op.kind) {
    case EAKind::Indirect:
        return "const uint32_t " + name + " = " + a + ";";
    case EAKind::PostInc:
        return "const uint32_t " + name + " = " + a + "; " + a + " += " +
               std::to_string(pointer_step(op, size)) + "u;";
    case EAKind::PreDec:
        return a + " -= " + std::to_string(pointer_step(op, size)) +
               "u; const uint32_t " + name + " = " + a + ";";
    case EAKind::Displacement:
        return "const uint32_t " + name + " = " + a + " + " +
               hex(static_cast<u32>(op.displacement)) + ";";
    case EAKind::IndexIndirect: case EAKind::PcIndex:
        return "const uint32_t " + name + " = " + indexed_address(op) + ";";
    case EAKind::AbsW:
    case EAKind::AbsL:
    case EAKind::PcDisplacement:
        // Statically known: folded to a constant rather than recomputed.
        return "const uint32_t " + name + " = " + hex(op.value) + ";";
    default:
        return {};
    }
}

std::string ea_read(const Operand& op, Size size, const std::string& name,
                    bool ram_68020) {
    switch (op.kind) {
    case EAKind::DataReg:
        switch (size) {
        case Size::Byte: return "(cpu.d[" + std::to_string(op.reg) + "] & 0xffu)";
        case Size::Word: return "(cpu.d[" + std::to_string(op.reg) + "] & 0xffffu)";
        default: return "cpu.d[" + std::to_string(op.reg) + "]";
        }
    case EAKind::AddrReg:
        return size == Size::Word
                   ? "(cpu.a[" + std::to_string(op.reg) + "] & 0xffffu)"
                   : "cpu.a[" + std::to_string(op.reg) + "]";
    case EAKind::Immediate:
        return hex(op.value);
    case EAKind::Ccr: return "((uint32_t)cpu.ccr())";
    case EAKind::Sr: return "((uint32_t)cpu.sr())";
    case EAKind::Usp: return "cpu.inactive_sp()";
    default:
        if (ram_68020 && size != Size::Byte)
            return std::string("read_ram") + width(size) + "_68020(rt, " + name + ")";
        return std::string(read_fn(size)) + "(" + name + ")";
    }
}

std::string ea_write(const Operand& op, Size size, const std::string& name,
                     const std::string& value, bool ram_68020) {
    switch (op.kind) {
    case EAKind::DataReg: {
        const std::string r = "cpu.d[" + std::to_string(op.reg) + "]";
        switch (size) {
        case Size::Byte: return r + " = replace_lo8(" + r + ", (uint8_t)(" + value + "));";
        case Size::Word: return r + " = replace_lo16(" + r + ", (uint16_t)(" + value + "));";
        default: return r + " = (" + value + ");";
        }
    }
    case EAKind::AddrReg: {
        const std::string r = "cpu.a[" + std::to_string(op.reg) + "]";
        // Writes to an address register are full width, sign-extended from a
        // word.
        return size == Size::Word
                   ? r + " = sign_extend_16((uint16_t)(" + value + "));"
                   : r + " = (" + value + ");";
    }
    case EAKind::Ccr: return "cpu.set_ccr((uint8_t)(" + value + "));";
    case EAKind::Sr: return "cpu.set_sr((uint16_t)(" + value + "));";
    case EAKind::Usp:
        return "if (cpu.s) cpu.usp = (" + value + "); else cpu.ssp = (" + value + ");";
    default:
        if (ram_68020 && size != Size::Byte)
            return std::string("write_ram") + width(size) + "_68020(rt, " + name +
                   ", (" + cast_type(size) + ")(" + value + "));";
        return std::string(write_fn(size)) + "(" + name + ", (" +
               cast_type(size) + ")(" + value + "));";
    }
}

bool touches_memory(const DecodedInstruction& insn) {
    // A normal LEA only computes an address, but memory-indirect LEA reads
    // the pointer before it can return that address.
    if (insn.mnemonic == Mnemonic::Lea) return insn.src.index.preindexed_indirect;
    return insn.src.is_memory() || insn.dst.is_memory() ||
           insn.mnemonic == Mnemonic::Bsr || insn.mnemonic == Mnemonic::Jsr ||
           insn.mnemonic == Mnemonic::Rts || insn.mnemonic == Mnemonic::Rte ||
           insn.mnemonic == Mnemonic::Rtr || insn.mnemonic == Mnemonic::Pea ||
           insn.mnemonic == Mnemonic::Link || insn.mnemonic == Mnemonic::Unlk ||
           insn.mnemonic == Mnemonic::Movem || insn.mnemonic == Mnemonic::Movep;
}

std::string cond_expr(Cond cc) {
    return std::string("test_cond(cpu, Cond::") + [&] {
        switch (cc) {
        case Cond::T: return "T";
        case Cond::F: return "F";
        case Cond::HI: return "HI";
        case Cond::LS: return "LS";
        case Cond::CC: return "CC";
        case Cond::CS: return "CS";
        case Cond::NE: return "NE";
        case Cond::EQ: return "EQ";
        case Cond::VC: return "VC";
        case Cond::VS: return "VS";
        case Cond::PL: return "PL";
        case Cond::MI: return "MI";
        case Cond::GE: return "GE";
        case Cond::LT: return "LT";
        case Cond::GT: return "GT";
        default: return "LE";
        }
    }() + ")";
}

// The address an operand denotes, as an expression, for LEA/PEA/JMP/JSR.
std::string address_expr(const Operand& op) {
    const std::string a = "cpu.a[" + std::to_string(op.reg) + "]";
    switch (op.kind) {
    case EAKind::Indirect: return a;
    case EAKind::Displacement:
        return "(" + a + " + " + hex(static_cast<u32>(op.displacement)) + ")";
    case EAKind::IndexIndirect: case EAKind::PcIndex:
        return indexed_address(op);
    case EAKind::AbsW:
    case EAKind::AbsL:
    case EAKind::PcDisplacement:
        return hex(op.value);
    default: return "0u";
    }
}

bool supported_68020_fragment(const DecodedInstruction& insn) {
    switch (insn.mnemonic) {
    case Mnemonic::Bfffo:
        return insn.src.kind == EAKind::DataReg;
    case Mnemonic::Nop:
    case Mnemonic::Move: case Mnemonic::Movea: case Mnemonic::Moveq: case Mnemonic::Exg:
    case Mnemonic::MoveFromSr:
    case Mnemonic::Lea: case Mnemonic::Pea:
    case Mnemonic::Bfextu: case Mnemonic::Bfins:
    case Mnemonic::Bra: case Mnemonic::Bcc: case Mnemonic::Dbcc: case Mnemonic::Bsr:
    case Mnemonic::Jmp: case Mnemonic::Jsr: case Mnemonic::Rts: case Mnemonic::Rte:
    case Mnemonic::Add: case Mnemonic::Adda: case Mnemonic::Addi: case Mnemonic::Addq:
    case Mnemonic::Addx:
    case Mnemonic::Sub: case Mnemonic::Suba: case Mnemonic::Subi: case Mnemonic::Subq:
    case Mnemonic::Cmp: case Mnemonic::Cmpa: case Mnemonic::Cmpi: case Mnemonic::Cmpm:
    case Mnemonic::Tst:
    case Mnemonic::And: case Mnemonic::Andi: case Mnemonic::Or: case Mnemonic::Ori:
    case Mnemonic::Eor: case Mnemonic::Eori:
    case Mnemonic::Clr: case Mnemonic::Scc:
    case Mnemonic::Neg: case Mnemonic::Not: case Mnemonic::Swap: case Mnemonic::Ext:
    case Mnemonic::Muls: case Mnemonic::Mulu: case Mnemonic::Unpk: case Mnemonic::Pack:
    case Mnemonic::MoveToCcr: case Mnemonic::Abcd:
    case Mnemonic::Btst: case Mnemonic::Bchg: case Mnemonic::Bclr: case Mnemonic::Bset:
    case Mnemonic::Divu: case Mnemonic::Divs:
    case Mnemonic::Asl: case Mnemonic::Asr: case Mnemonic::Lsl: case Mnemonic::Lsr:
    case Mnemonic::Rol: case Mnemonic::Ror: case Mnemonic::Roxl: case Mnemonic::Roxr:
    case Mnemonic::Movem:
        return true;
    default:
        return false;
    }
}

} // namespace

std::string block_symbol(u32 address, u32 variant) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "block_%08x", address);
    std::string symbol = buf;
    if (variant) symbol += "_v" + std::to_string(variant);
    return symbol;
}

// ---------------------------------------------------------------------------

void CodeGenerator::emit_instruction(std::string& out, const DecodedInstruction& insn,
                                     const char* indent) {
    const std::string pc = hex(insn.pc);
    const std::string next = hex(insn.next_pc());
    const std::string cycles = std::to_string(insn.base_cycles);
    const Size size = insn.size;
    const std::string w = width(size);
    const bool ram_68020 = analysis_.decoder_cpu == DecodeCpu::M68020;
    const bool timed = manifest_.options.emit_cycle_accounting;
    const bool writes_sr = insn.dst.kind == EAKind::Sr || insn.mnemonic == Mnemonic::Rte ||
                           insn.mnemonic == Mnemonic::Stop;
    const std::string push_stack32 = ram_68020 ? "push_ram32_68020(rt, cpu, " : "rt.push32(cpu, ";
    const std::string pop_return = ram_68020 ? "pop_ram32_68020(rt, cpu)" : "rt.pop32(cpu)";

    if (manifest_.options.emit_instruction_comments) {
        char buf[128];
        std::snprintf(buf, sizeof buf, "%s// %08x  %s\n", indent, insn.pc,
                      disassemble(insn).c_str());
        out += buf;
    }

    auto line = [&](const std::string& text) { out += indent + text + "\n"; };
    auto advance = [&](const std::string& resume, const char* nested = "",
                       const std::string& clocks = "") {
        if (!timed) return;
        const char* traced = writes_sr ? "trace_at_start" : "cpu.t1";
        line(std::string(nested) + "ARECOMP_ADVANCE_68000(" +
             (clocks.empty() ? cycles : clocks) + ", " + resume + ", " + traced + ");");
    };
    // An aborting exception skips the completed-instruction trace check.
    auto raise = [&](const std::string& vector, const std::string& stacked) {
        line("rt.advance_cpu_cycles(cpu, " + cycles + ");");
        line("return rt.enter_exception(cpu, " + vector + ", " + stacked + ");");
    };
    const std::string trap_return = timed ? "return rt.enter_instruction_trap(cpu, "
                                          : "return rt.enter_exception(cpu, ";

    if (touches_memory(insn)) line("ARECOMP_INSN(" + pc + ");");

    const auto read_operand = [&](const Operand& op, Size operand_size, const std::string& address) {
        return ea_read(op, operand_size, address, ram_68020);
    };
    const auto write_operand = [&](const Operand& op, Size operand_size, const std::string& address,
                                   const std::string& value) {
        return ea_write(op, operand_size, address, value, ram_68020);
    };

    // Undecodable opcodes route to the right guest vector. Never skipped.
    if (!insn.valid()) {
        const char* vector = insn.mnemonic == Mnemonic::LineA   ? "Vector::LineA"
                             : insn.mnemonic == Mnemonic::LineF ? "Vector::LineF"
                                                                : "Vector::IllegalInstruction";
        raise(vector, pc);
        return;
    }

    if (ram_68020 && insn.mnemonic == Mnemonic::Rte) {
        line("return rte_ram_68020(rt, cpu, " + pc + ");");
        return;
    }

    if (ram_68020 && (insn.flags & INSN_PRIVILEGED)) {
        line("if (!cpu.s) throw FatalError{\"68020 privilege violation requires host exception entry\", " + pc + "};");
    } else if (insn.flags & INSN_PRIVILEGED) {
        line("if (!cpu.s) {");
        line("    rt.advance_cpu_cycles(cpu, " + cycles + ");");
        line("    return rt.enter_exception(cpu, Vector::PrivilegeViolation, " + pc + ");");
        line("}");
    }
    if (timed && writes_sr) line("const bool trace_at_start = cpu.t1;");

    const std::string src_ea = "ea_src";
    const std::string dst_ea = "ea_dst";
    const std::string src_setup = ea_setup(insn.src, size, src_ea);
    const std::string dst_setup = ea_setup(insn.dst, size, dst_ea);

    switch (insn.mnemonic) {
    case Mnemonic::Nop:
    case Mnemonic::Reset:
        break;

    case Mnemonic::Move: {
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const " + std::string(cast_type(size)) + " value = (" +
             std::string(cast_type(size)) + ")" + read_operand(insn.src, size, src_ea) + ";");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    logic_flags" + w + "(cpu, value);");
        line("    " + write_operand(insn.dst, size, dst_ea, "value"));
        line("}");
        break;
    }

    case Mnemonic::Movea: {
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    " + write_operand(insn.dst, size, dst_ea, read_operand(insn.src, size, src_ea)));
        line("}");
        break;
    }

    case Mnemonic::Bfextu: case Mnemonic::Bfins: case Mnemonic::Bfffo: {
        const auto& field = insn.bit_field;
        const std::string offset = bit_field_operand(field.offset, field.dynamic_offset);
        const std::string bits = bit_field_operand(field.width, field.dynamic_width);
        const std::string arguments = ", " + offset + ", " + bits + ");";
        if (insn.mnemonic == Mnemonic::Bfffo) {
            line(reg_name(insn.dst) + " = bfffo_register(cpu, " + reg_name(insn.src) + arguments);
        } else if (insn.mnemonic == Mnemonic::Bfextu) {
            const std::string value = insn.src.is_memory()
                ? "bfextu_memory(cpu, rt, " + address_expr(insn.src) + arguments
                : "bfextu_register(cpu, " + reg_name(insn.src) + arguments;
            line(reg_name(insn.dst) + " = " + value);
        } else {
            const std::string destination = insn.dst.is_memory()
                ? "bfins_memory(cpu, rt, " + address_expr(insn.dst)
                : "bfins_register(cpu, " + reg_name(insn.dst);
            line(destination + ", " + reg_name(insn.src) + arguments);
        }
        break;
    }

    case Mnemonic::Moveq:
        line("cpu.d[" + std::to_string(insn.dst.reg) + "] = " + hex(insn.src.value) + ";");
        line("logic_flags32(cpu, cpu.d[" + std::to_string(insn.dst.reg) + "]);");
        break;

    case Mnemonic::Lea:
        line("cpu.a[" + std::to_string(insn.dst.reg) + "] = " +
             address_expr(insn.src) + ";");
        break;

    case Mnemonic::Pea:
        line(push_stack32 + address_expr(insn.src) + ");");
        break;

    case Mnemonic::Clr:
        line("{");
        if (!dst_setup.empty()) line("    " + dst_setup);
        // A 68000 CLR reads before writing, which is observable on hardware.
        if (!ram_68020 && insn.dst.is_memory())
            line("    (void)" + read_operand(insn.dst, size, dst_ea) + ";");
        line("    " + write_operand(insn.dst, size, dst_ea, "0"));
        line("    clr_flags(cpu);");
        line("}");
        break;

    case Mnemonic::Tst:
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    logic_flags" + w + "(cpu, " + read_operand(insn.src, size, src_ea) + ");");
        line("}");
        break;

    case Mnemonic::Add: case Mnemonic::Addi: case Mnemonic::Addq:
    case Mnemonic::Sub: case Mnemonic::Subi: case Mnemonic::Subq:
    case Mnemonic::And: case Mnemonic::Andi:
    case Mnemonic::Or:  case Mnemonic::Ori:
    case Mnemonic::Eor: case Mnemonic::Eori: {
        // ADDQ/SUBQ targeting an address register are full width and set no
        // flags, whatever the encoded size says.
        if ((insn.mnemonic == Mnemonic::Addq || insn.mnemonic == Mnemonic::Subq) &&
            insn.dst.kind == EAKind::AddrReg) {
            const char* op = insn.mnemonic == Mnemonic::Addq ? " += " : " -= ";
            line("cpu.a[" + std::to_string(insn.dst.reg) + "]" + op +
                 hex(insn.src.value) + ";");
            break;
        }
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const uint32_t src = " + read_operand(insn.src, size, src_ea) + ";");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint32_t dst = " + read_operand(insn.dst, size, dst_ea) + ";");
        switch (insn.mnemonic) {
        case Mnemonic::Add: case Mnemonic::Addi: case Mnemonic::Addq:
            line("    const uint32_t res = add" + w + "(cpu, dst, src);");
            break;
        case Mnemonic::Sub: case Mnemonic::Subi: case Mnemonic::Subq:
            line("    const uint32_t res = sub" + w + "(cpu, dst, src);");
            break;
        case Mnemonic::And: case Mnemonic::Andi:
            line("    const uint32_t res = dst & src;");
            line("    logic_flags" + w + "(cpu, res);");
            break;
        case Mnemonic::Or: case Mnemonic::Ori:
            line("    const uint32_t res = dst | src;");
            line("    logic_flags" + w + "(cpu, res);");
            break;
        default:
            line("    const uint32_t res = dst ^ src;");
            line("    logic_flags" + w + "(cpu, res);");
            break;
        }
        line("    " + write_operand(insn.dst, size, dst_ea, "res"));
        line("}");
        break;
    }

    case Mnemonic::Adda: case Mnemonic::Suba: {
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        const std::string value =
            size == Size::Word
                ? "sign_extend_16((uint16_t)" + read_operand(insn.src, size, src_ea) + ")"
                : read_operand(insn.src, size, src_ea);
        line("    const uint32_t src = " + value + ";");
        line("    cpu.a[" + std::to_string(insn.dst.reg) + "] " +
             (insn.mnemonic == Mnemonic::Adda ? "+= src;" : "-= src;"));
        line("}");
        break;
    }

    case Mnemonic::Cmp: case Mnemonic::Cmpi: case Mnemonic::Cmpm:
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const uint32_t src = " + read_operand(insn.src, size, src_ea) + ";");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint32_t dst = " + read_operand(insn.dst, size, dst_ea) + ";");
        line("    cmp" + w + "(cpu, dst, src);");
        line("}");
        break;

    case Mnemonic::Cmpa:
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const uint32_t src = " +
             (size == Size::Word
                  ? "sign_extend_16((uint16_t)" + read_operand(insn.src, size, src_ea) + ")"
                  : read_operand(insn.src, size, src_ea)) + ";");
        line("    cmp32(cpu, cpu.a[" + std::to_string(insn.dst.reg) + "], src);");
        line("}");
        break;

    case Mnemonic::Addx: case Mnemonic::Subx: {
        const char* fn = insn.mnemonic == Mnemonic::Addx ? "addx" : "subx";
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const uint32_t src = " + read_operand(insn.src, size, src_ea) + ";");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint32_t dst = " + read_operand(insn.dst, size, dst_ea) + ";");
        line("    const uint32_t res = " + std::string(fn) + w + "(cpu, dst, src);");
        line("    " + write_operand(insn.dst, size, dst_ea, "res"));
        line("}");
        break;
    }

    case Mnemonic::Neg: case Mnemonic::Negx: case Mnemonic::Not: {
        line("{");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint32_t dst = " + read_operand(insn.dst, size, dst_ea) + ";");
        if (insn.mnemonic == Mnemonic::Neg)
            line("    const uint32_t res = neg" + w + "(cpu, dst);");
        else if (insn.mnemonic == Mnemonic::Negx)
            line("    const uint32_t res = negx" + w + "(cpu, dst);");
        else {
            line("    const uint32_t res = ~dst;");
            line("    logic_flags" + w + "(cpu, res);");
        }
        line("    " + write_operand(insn.dst, size, dst_ea, "res"));
        line("}");
        break;
    }

    case Mnemonic::Nbcd:
        line("{");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint8_t dst = (uint8_t)" + read_operand(insn.dst, Size::Byte, dst_ea) + ";");
        line("    " + write_operand(insn.dst, Size::Byte, dst_ea, "nbcd(cpu, dst)"));
        line("}");
        break;

    case Mnemonic::Abcd: case Mnemonic::Sbcd: {
        const char* fn = insn.mnemonic == Mnemonic::Sbcd ? "sbcd" : ram_68020 ? "abcd_68020" : "abcd";
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const uint8_t src = (uint8_t)" + read_operand(insn.src, Size::Byte, src_ea) + ";");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint8_t dst = (uint8_t)" + read_operand(insn.dst, Size::Byte, dst_ea) + ";");
        line("    " + write_operand(insn.dst, Size::Byte, dst_ea,
                               std::string(fn) + "(cpu, dst, src)"));
        line("}");
        break;
    }

    case Mnemonic::Mulu: case Mnemonic::Muls: {
        const char* fn = insn.mnemonic == Mnemonic::Mulu ? "mulu" : "muls";
        const std::string d = "cpu.d[" + std::to_string(insn.dst.reg) + "]";
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        if (size == Size::Long) {
            const auto& product = insn.long_multiply;
            line("    const uint32_t src = " + read_operand(insn.src, Size::Long, src_ea) + ";");
            line("    const uint64_t res = multiply_long_68020(cpu, " + d + ", src, " +
                 (insn.mnemonic == Mnemonic::Muls ? "true" : "false") + ", " +
                 (product.wide_result ? "true" : "false") + ");");
            line("    " + d + " = (uint32_t)res;");
            if (product.wide_result)
                line("    cpu.d[" + std::to_string(product.high_reg) + "] = (uint32_t)(res >> 32);");
        } else {
            line("    const uint16_t src = (uint16_t)" + read_operand(insn.src, Size::Word, src_ea) + ";");
            line("    " + d + " = " + fn + "(cpu, (uint16_t)" + d + ", src);");
            if (manifest_.options.emit_cycle_accounting)
                line("    rt.advance_cpu_cycles(cpu, timing::" + std::string(fn) + "_variable_clocks(src));");
        }
        line("}");
        break;
    }

    case Mnemonic::Unpk: case Mnemonic::Pack: {
        const bool pack = insn.mnemonic == Mnemonic::Pack;
        const auto source_size = pack ? Size::Word : Size::Byte;
        const auto destination_size = pack ? Size::Byte : Size::Word;
        const auto source_setup = ea_setup(insn.src, source_size, src_ea);
        const auto destination_setup = ea_setup(insn.dst, destination_size, dst_ea);
        line("{");
        if (!source_setup.empty()) line("    " + source_setup);
        const std::string conversion = pack ? "pack_bcd_68020" : "unpack_bcd_68020";
        line("    const auto res = " + conversion + "(" +
             read_operand(insn.src, source_size, src_ea) + ", " + hex16(insn.adjustment) + ");");
        if (!destination_setup.empty()) line("    " + destination_setup);
        line("    " + write_operand(insn.dst, destination_size, dst_ea, "res"));
        line("}");
        break;
    }

    case Mnemonic::Divu: case Mnemonic::Divs: {
        const bool signed_divide = insn.mnemonic == Mnemonic::Divs;
        const std::string signed_operands = signed_divide ? "true" : "false";
        const std::string d = "cpu.d[" + std::to_string(insn.dst.reg) + "]";
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        if (size == Size::Long) {
            const auto& division = insn.long_divide;
            const std::string r = "cpu.d[" + std::to_string(division.remainder_reg) + "]";
            line("    const uint32_t src = " + read_operand(insn.src, size, src_ea) + ";");
            line("    const auto result = divide_long_68020(cpu, " + d + ", " + r + ", src, " +
                 signed_operands + ", " +
                 (division.wide_dividend ? "true" : "false") + ");");
            line("    if (result.status == LongDivideStatus::DivideByZero)");
            line("        throw DivideByZero68020{" + pc + ", " + next + "};");
            line("    if (result.status == LongDivideStatus::Complete) {");
            if (division.remainder_reg != insn.dst.reg)
                line("        " + r + " = result.remainder;");
            line("        " + d + " = result.quotient;");
            line("    }");
        } else {
            line("    const uint16_t src = (uint16_t)" + read_operand(insn.src, Size::Word, src_ea) + ";");
            if (ram_68020) {
                line("    const auto r = divide_word_68020(cpu, " + d + ", src, " + signed_operands + ");");
                line("    if (r.divide_by_zero) throw DivideByZero68020{" + pc + ", " + next + "};");
            } else {
                const std::string fn = signed_divide ? "divs" : "divu";
                line("    const DivResult r = " + fn + "(cpu, " + d + ", src);");
                line("    if (r.divide_by_zero) {");
                line("        rt.advance_cpu_cycles(cpu, " + cycles + ");");
                line("        " + trap_return + "Vector::DivideByZero, " + next + ");");
                line("    }");
            }
            line("    if (!r.overflow) " + d + " = r.value;");
        }
        line("}");
        break;
    }

    case Mnemonic::Ext: {
        const std::string d = "cpu.d[" + std::to_string(insn.dst.reg) + "]";
        if (size == Size::Word) {
            line(d + " = replace_lo16(" + d + ", (uint16_t)sign_extend_8((uint8_t)" + d + "));");
            line("logic_flags16(cpu, " + d + ");");
        } else {
            line(d + " = sign_extend_16((uint16_t)" + d + ");");
            line("logic_flags32(cpu, " + d + ");");
        }
        break;
    }

    case Mnemonic::Swap: {
        const std::string d = "cpu.d[" + std::to_string(insn.dst.reg) + "]";
        line(d + " = (" + d + " >> 16) | (" + d + " << 16);");
        line("logic_flags32(cpu, " + d + ");");
        break;
    }

    case Mnemonic::Exg: {
        const std::string a = reg_name(insn.src);
        const std::string b = reg_name(insn.dst);
        line("{ const uint32_t t = " + a + "; " + a + " = " + b + "; " + b + " = t; }");
        break;
    }

    case Mnemonic::Btst: case Mnemonic::Bchg: case Mnemonic::Bclr:
    case Mnemonic::Bset: {
        const bool to_register = insn.dst.kind == EAKind::DataReg;
        const Size op_size = to_register ? Size::Long : Size::Byte;
        const std::string mask = to_register ? "31u" : "7u";
        line("{");
        const std::string bit_src =
            insn.src.kind == EAKind::DataReg
                ? "cpu.d[" + std::to_string(insn.src.reg) + "]"
                : hex(insn.src.value);
        line("    const unsigned bit = (unsigned)((" + bit_src + ") & " + mask + ");");
        const std::string setup = ea_setup(insn.dst, op_size, dst_ea);
        if (!setup.empty()) line("    " + setup);
        line("    const uint32_t value = " + read_operand(insn.dst, op_size, dst_ea) + ";");
        line("    btst_flag(cpu, value, bit);");
        if (insn.mnemonic != Mnemonic::Btst) {
            const char* op = insn.mnemonic == Mnemonic::Bchg   ? "value ^ (1u << bit)"
                             : insn.mnemonic == Mnemonic::Bclr ? "value & ~(1u << bit)"
                                                               : "value | (1u << bit)";
            line("    " + write_operand(insn.dst, op_size, dst_ea, op));
        }
        line("}");
        break;
    }

    case Mnemonic::Tas:
        line("{");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint8_t value = (uint8_t)" + read_operand(insn.dst, Size::Byte, dst_ea) + ";");
        line("    logic_flags8(cpu, value);");
        line("    " + write_operand(insn.dst, Size::Byte, dst_ea, "value | 0x80u"));
        line("}");
        break;

    case Mnemonic::Asl: case Mnemonic::Asr: case Mnemonic::Lsl:
    case Mnemonic::Lsr: case Mnemonic::Rol: case Mnemonic::Ror:
    case Mnemonic::Roxl: case Mnemonic::Roxr: {
        const char* fn = [&] {
            switch (insn.mnemonic) {
            case Mnemonic::Asl: return "asl";
            case Mnemonic::Asr: return "asr";
            case Mnemonic::Lsl: return "lsl";
            case Mnemonic::Lsr: return "lsr";
            case Mnemonic::Rol: return "rol";
            case Mnemonic::Ror: return "ror";
            case Mnemonic::Roxl: return "roxl";
            default: return "roxr";
            }
        }();
        if (insn.dst.kind == EAKind::DataReg) {
            const std::string count =
                insn.src.kind == EAKind::DataReg
                    ? "(unsigned)(cpu.d[" + std::to_string(insn.src.reg) + "] & 63u)"
                    : std::to_string(insn.src.value) + "u";
            const std::string d = "cpu.d[" + std::to_string(insn.dst.reg) + "]";
            line("{");
            line("    const unsigned count = " + count + ";");
            line("    const uint32_t res = " + std::string(fn) + w + "(cpu, " +
                 read_operand(insn.dst, size, dst_ea) + ", count);");
            line("    " + write_operand(insn.dst, size, dst_ea, "res"));
            // MC68000 register shifts/rotates: 6 (byte/word) or 8 (long)
            // fixed clocks plus two per bit. Capture count before writing a
            // possibly aliased destination, including counts greater than width.
            if (manifest_.options.emit_cycle_accounting)
                line("    rt.advance_cpu_cycles(cpu, 2u * count);");
            line("}");
        } else {
            // Memory form: one bit, one word.
            line("{");
            const std::string setup = ea_setup(insn.dst, Size::Word, dst_ea);
            if (!setup.empty()) line("    " + setup);
            line("    const uint32_t res = " + std::string(fn) + "16(cpu, " +
                 read_operand(insn.dst, Size::Word, dst_ea) + ", 1u);");
            line("    " + write_operand(insn.dst, Size::Word, dst_ea, "res"));
            line("}");
        }
        break;
    }

    case Mnemonic::Scc:
        line("{");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    const uint8_t value = " + cond_expr(insn.condition) +
             " ? 0xffu : 0x00u;");
        line("    " + write_operand(insn.dst, Size::Byte, dst_ea, "value"));
        line("}");
        break;

    case Mnemonic::MoveFromSr:
        line("{");
        if (!dst_setup.empty()) line("    " + dst_setup);
        line("    " + write_operand(insn.dst, Size::Word, dst_ea, "cpu.sr()"));
        line("}");
        break;

    case Mnemonic::MoveToCcr:
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    cpu.set_ccr((uint8_t)(" + read_operand(insn.src, Size::Word, src_ea) +
             " & SR_CCR_MASK));");
        line("}");
        break;

    case Mnemonic::MoveToSr:
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    cpu.set_sr((uint16_t)" + read_operand(insn.src, Size::Word, src_ea) + ");");
        line("}");
        break;

    case Mnemonic::MoveAnToUsp:
        line("cpu.usp = cpu.a[" + std::to_string(insn.src.reg) + "];");
        break;
    case Mnemonic::MoveUspToAn:
        line("cpu.a[" + std::to_string(insn.dst.reg) + "] = cpu.usp;");
        break;

    case Mnemonic::OriToCcr:
        line("cpu.set_ccr((uint8_t)((cpu.ccr() | " + hex(insn.src.value) + ") & SR_CCR_MASK));");
        break;
    case Mnemonic::AndiToCcr:
        line("cpu.set_ccr((uint8_t)(cpu.ccr() & " + hex(insn.src.value) + " & SR_CCR_MASK));");
        break;
    case Mnemonic::EoriToCcr:
        line("cpu.set_ccr((uint8_t)((cpu.ccr() ^ " + hex(insn.src.value) + ") & SR_CCR_MASK));");
        break;
    case Mnemonic::OriToSr:
        line("cpu.set_sr((uint16_t)(cpu.sr() | " + hex16(insn.src.value) + "));");
        break;
    case Mnemonic::AndiToSr:
        line("cpu.set_sr((uint16_t)(cpu.sr() & " + hex16(insn.src.value) + "));");
        break;
    case Mnemonic::EoriToSr:
        line("cpu.set_sr((uint16_t)(cpu.sr() ^ " + hex16(insn.src.value) + "));");
        break;

    case Mnemonic::Link: {
        const std::string a = "cpu.a[" + std::to_string(insn.dst.reg) + "]";
        line("rt.push32(cpu, " + a + ");");
        line(a + " = cpu.a[7];");
        line("cpu.a[7] += " + hex(sign_extend_16(static_cast<u16>(insn.src.value))) + ";");
        break;
    }

    case Mnemonic::Unlk: {
        const std::string a = "cpu.a[" + std::to_string(insn.dst.reg) + "]";
        line("cpu.a[7] = " + a + ";");
        line(a + " = rt.pop32(cpu);");
        break;
    }

    case Mnemonic::Movem: {
        // The register mask is known at translation time, so this becomes a
        // straight-line sequence rather than a loop over a runtime mask.
        const bool to_registers = insn.dst.kind == EAKind::RegList;
        const u16 mask = static_cast<u16>(to_registers ? insn.dst.value : insn.src.value);
        const Operand& ea = to_registers ? insn.src : insn.dst;
        const u32 step = size_bytes(size);
        line("{");
        if (!to_registers && ea.kind == EAKind::PreDec) {
            const std::string a = "cpu.a[" + std::to_string(ea.reg) + "]";
            line("    uint32_t ea = " + a + ";");
            for (int i = 0; i < 16; ++i) {
                if (!(mask & (1u << i))) continue;
                const int index = 15 - i;   // predecrement reverses the mask
                std::string value = index < 8
                                            ? "cpu.d[" + std::to_string(index) + "]"
                                            : "cpu.a[" + std::to_string(index - 8) + "]";
                // On 68020, a listed predecrement base supplies its initial
                // value minus one operand, regardless of transfer position.
                if (ram_68020 && index == 8 + ea.reg)
                    value += " - " + std::to_string(step) + "u";
                line("    ea -= " + std::to_string(step) + "u;");
                line("    " + write_operand(ea, size, "ea", value));
            }
            line("    " + a + " = ea;");
        } else {
            const std::string base = ea.kind == EAKind::PostInc
                                         ? "cpu.a[" + std::to_string(ea.reg) + "]"
                                         : address_expr(ea);
            line("    uint32_t ea = " + base + ";");
            for (int i = 0; i < 16; ++i) {
                if (!(mask & (1u << i))) continue;
                const std::string reg = i < 8 ? "cpu.d[" + std::to_string(i) + "]"
                                              : "cpu.a[" + std::to_string(i - 8) + "]";
                if (to_registers) {
                    // MOVEM.W to a register sign-extends to the full 32 bits.
                    const std::string value = read_operand(ea, size, "ea");
                    line("    " + reg + " = " +
                         (size == Size::Word ? "sign_extend_16(" + value + ")" : value) + ";");
                } else {
                    line("    " + write_operand(ea, size, "ea", reg));
                }
                line("    ea += " + std::to_string(step) + "u;");
            }
            if (ea.kind == EAKind::PostInc)
                line("    cpu.a[" + std::to_string(ea.reg) + "] = ea;");
        }
        line("}");
        break;
    }

    case Mnemonic::Movep: {
        const bool to_memory = insn.dst.kind == EAKind::Displacement;
        const Operand& mem = to_memory ? insn.dst : insn.src;
        const u8 dreg = to_memory ? insn.src.reg : insn.dst.reg;
        const int count = size == Size::Long ? 4 : 2;
        const std::string d = "cpu.d[" + std::to_string(dreg) + "]";
        line("{");
        line("    uint32_t ea = cpu.a[" + std::to_string(mem.reg) + "] + " +
             hex(static_cast<u32>(mem.displacement)) + ";");
        if (to_memory) {
            for (int i = count - 1; i >= 0; --i) {
                line("    rt.write8(ea, (uint8_t)(" + d + " >> " +
                     std::to_string(8 * i) + "));");
                line("    ea += 2u;");
            }
        } else {
            line("    uint32_t value = 0;");
            for (int i = count - 1; i >= 0; --i) {
                line("    value |= (uint32_t)rt.read8(ea) << " + std::to_string(8 * i) + ";");
                line("    ea += 2u;");
            }
            line("    " + std::string(size == Size::Long
                                          ? d + " = value;"
                                          : d + " = replace_lo16(" + d + ", (uint16_t)value);"));
        }
        line("}");
        break;
    }

    case Mnemonic::Chk: {
        line("{");
        if (!src_setup.empty()) line("    " + src_setup);
        line("    const int16_t bound = (int16_t)" + read_operand(insn.src, Size::Word, src_ea) + ";");
        line("    const int16_t value = (int16_t)cpu.d[" + std::to_string(insn.dst.reg) + "];");
        line("    if (value < 0 || value > bound) {");
        line("        cpu.n = value < 0;");
        line("        rt.advance_cpu_cycles(cpu, " + cycles + ");");
            line("        " + trap_return + "Vector::ChkInstruction, " + next + ");");
        line("    }");
        line("}");
        break;
    }

    case Mnemonic::Trapv:
        line("if (cpu.v) {");
        line("    rt.advance_cpu_cycles(cpu, " + cycles + ");");
        line("    " + trap_return + "Vector::TrapV, " + next + ");");
        line("}");
        break;

    // --- control transfers: these end the block ---------------------------

    case Mnemonic::Bra:
        advance(hex(insn.target));
        line("return " + hex(insn.target) + ";");
        return;

    case Mnemonic::Bcc:
        line("{");
        line("    const bool taken = " + cond_expr(insn.condition) + ";");
        line("    const uint32_t next = taken ? " +
             hex(insn.target) + " : " + next + ";");
        advance("next", "    ", insn.size == Size::Byte ? "taken ? 10u : 8u" : "taken ? 10u : 12u");
        line("    return next;");
        line("}");
        return;

    case Mnemonic::Bsr:
        line(push_stack32 + next + ");");
        advance(hex(insn.target));
        line("return " + hex(insn.target) + ";");
        return;

    case Mnemonic::Dbcc: {
        const std::string d = "cpu.d[" + std::to_string(insn.dst.reg) + "]";
        line("{");
        line("    uint32_t next = " + next + ";");
        if (manifest_.options.emit_cycle_accounting) line("    uint32_t clocks = 12u;");
        line("    if (!" + cond_expr(insn.condition) + ") {");
        line("        const uint16_t counter = (uint16_t)(" + d + " - 1u);");
        line("        " + d + " = replace_lo16(" + d + ", counter);");
        line("        if (counter != 0xffffu) next = " + hex(insn.target) + ";");
        if (manifest_.options.emit_cycle_accounting) line("        clocks = counter != 0xffffu ? 10u : 14u;");
        line("    }");
        advance("next", "    ", "clocks");
        line("    return next;");
        line("}");
        return;
    }

    case Mnemonic::Jmp:
        if (insn.flags & INSN_INDIRECT) {
            line("{");
            line("    const uint32_t next = " + address_expr(insn.src) + " & rt.address_mask();");
            advance("next", "    ");
            line("    return next;");
            line("}");
        } else {
            advance(hex(insn.target));
            line("return " + hex(insn.target) + ";");
        }
        return;

    case Mnemonic::Jsr:
        line("{");
        // The target is computed before the return address is pushed, which
        // matters for jsr (a7) and similar.
        line("    const uint32_t target = " + address_expr(insn.src) + " & rt.address_mask();");
        line("    " + push_stack32 + next + ");");
        advance("target", "    ");
        line("    return target;");
        line("}");
        return;

    case Mnemonic::Rts:
        line("{");
        line("    const uint32_t next = " + pop_return + " & rt.address_mask();");
        advance("next", "    ");
        line("    return next;");
        line("}");
        return;

    case Mnemonic::Rtr:
        line("{");
        line("    cpu.set_ccr((uint8_t)(rt.pop16(cpu) & SR_CCR_MASK));");
        line("    const uint32_t next = rt.pop32(cpu) & rt.address_mask();");
        advance("next", "    ");
        line("    return next;");
        line("}");
        return;

    case Mnemonic::Rte:
        line("{");
        line("    const uint16_t sr = rt.pop16(cpu);");
        line("    const uint32_t next = rt.pop32(cpu) & rt.address_mask();");
        line("    cpu.set_sr(sr);");
        advance("next", "    ");
        line("    return next;");
        line("}");
        return;

    case Mnemonic::Trap:
        line("rt.advance_cpu_cycles(cpu, " + cycles + ");");
        line(std::string(timed ? "return rt.enter_instruction_trap(cpu, " : "return rt.enter_exception_index(cpu, ") +
             std::to_string(static_cast<u32>(Vector::TrapBase) + insn.src.value) +
             "u, " + next + ");");
        return;

    case Mnemonic::Stop:
        line("cpu.set_sr(" + hex16(insn.src.value) + ");");
        line("cpu.stopped = true;");
        advance(next);
        line("return " + next + ";");
        return;

    case Mnemonic::IllegalOp:
        raise("Vector::IllegalInstruction", pc);
        return;

    default:
        // Nothing reaches here while the translator covers the full 68000 user
        // instruction set, but an unsupported instruction must be a build
        // failure, never silently dropped code (rule 9).
        stats_.unsupported.push_back(mnemonic_name(insn.mnemonic));
        line("#error \"arecomp: no translation for " +
             std::string(mnemonic_name(insn.mnemonic)) + "\"");
        return;
    }

    advance(next);
}

std::string CodeGenerator::emit_block(const BasicBlock& block) {
    std::string out;
    char header[160];
    std::snprintf(header, sizeof header,
                  "// guest $%08x - $%08x, %zu instruction(s)\n"
                  "uint32_t %s(M68kState& cpu, Runtime& rt) {\n",
                  block.start, block.end, block.instructions.size(),
                  block_symbol(block.start, block.variant).c_str());
    out += header;

    // An interrupt can stack the PC of any following instruction. Dispatch
    // there on return, sharing the translated suffix with normal execution.
    const bool resumable = manifest_.options.emit_cycle_accounting &&
                           block.instructions.size() > 1;
    if (resumable) out += "    switch (cpu.pc) {\n";
    for (const DecodedInstruction& insn : block.instructions) {
        if (resumable) {
            if (insn.pc == block.start) {
                out += "    default: {\n";
            } else {
                out += "        [[fallthrough]];\n    case " + hex(insn.pc) + ": {\n";
            }
        }
        emit_instruction(out, insn, resumable ? "        " : "    ");
        if (resumable) out += "    }\n";
        ++stats_.instructions;
    }
    if (resumable) out += "    }\n";

    // A block that ran off its end without a transfer continues at the next
    // guest address, which the dispatcher resolves.
    const DecodedInstruction& last = block.instructions.back();
    if (!(last.flags & INSN_ENDS_BLOCK) || !last.valid()) {
        if (last.valid()) out += "    return " + hex(block.end) + ";\n";
    }
    out += "}\n\n";
    return out;
}

bool CodeGenerator::emit(const std::string& out_dir, std::string& error) {
    const std::string dir = out_dir + "/generated";
    const bool cpu_fragment = analysis_.decoder_cpu == DecodeCpu::M68020;
    if (cpu_fragment) {
        if (analysis_.has_errors() || analysis_.blocks.empty() || !analysis_.witnessed_blocks.empty()) {
            error = "68020 CPU fragment emission requires successful discovery";
            return false;
        }
        if (manifest_.options.emit_cycle_accounting) {
            error = "68020 CPU fragment emission requires cycle accounting disabled";
            return false;
        }
        for (const auto& [address, block] : analysis_.blocks) {
            for (const auto& insn : block.instructions) {
                if (!insn.valid() || !supported_68020_fragment(insn)) {
                    error = "unsupported 68020 CPU fragment instruction at " + hex(insn.pc);
                    return false;
                }
            }
        }
    }

    const auto blocks = analysis_.ordered_blocks();

    const u32 per_file = manifest_.options.blocks_per_file;
    const std::size_t file_count =
        blocks.empty() ? 1 : (blocks.size() + per_file - 1) / per_file;
    const bool fragment_sources = cpu_fragment &&
        analysis_.granularity == BlockGranularity::Instruction;
    std::vector<std::string> source_files;

    // Declarations, so the table can reference every block.
    {
        std::ofstream header(dir + "/blocks.hpp");
        if (!header) {
            error = "cannot write " + dir + "/blocks.hpp";
            return false;
        }
        header << "// Generated by arecomp. Do not edit.\n"
               << "#pragma once\n\n"
               << "#include \"amiga_recomp/recomp_prelude.hpp\"\n\n"
               << "namespace arecomp::generated {\n\n";
        for (const BasicBlock* block : blocks)
            header << "uint32_t " << block_symbol(block->start, block->variant)
                   << "(M68kState& cpu, Runtime& rt);\n";
        header << "\n// Installs every translated block into the dispatcher.\n"
               << "void install_blocks(BlockTable& table);\n\n"
               << "// Guest entry point recorded in the manifest.\n"
               << "constexpr uint32_t kEntryPoint = " << hex(manifest_.cpu.entry) << ";\n"
               << "\n} // namespace arecomp::generated\n";
    }

    for (std::size_t file = 0; file < file_count; ++file) {
        char name[64];
        std::snprintf(name, sizeof name, "blocks_%03zu.cpp", file);
        std::ofstream source(dir + "/" + name);
        if (!source) {
            error = "cannot write " + dir + "/" + name;
            return false;
        }
        source << "// Generated by arecomp from " << manifest_.name
               << ". Do not edit.\n"
               << "//\n"
               << "// A literal translation of "
               << (cpu_fragment ? "untimed MC68020 CPU fragments" : "MC68000 machine code")
               << ". Guest\n"
               << "// registers, guest addresses and guest flags are named\n"
               << "// directly; nothing here is recovered source.\n\n"
               << "#include \"blocks.hpp\"\n";
        if (cpu_fragment)
            source << "#include \"amiga_recomp/bit_field.hpp\"\n"
                   << "#include \"amiga_recomp/fragment_68020.hpp\"\n";
        source << "\nnamespace arecomp::generated {\n\n";

        const std::size_t begin = file * per_file;
        const std::size_t end = std::min(blocks.size(), begin + per_file);
        for (std::size_t i = begin; i < end; ++i) {
            source << emit_block(*blocks[i]);
            ++stats_.blocks;
        }
        source << "} // namespace arecomp::generated\n";
        if (fragment_sources) source_files.emplace_back(name);
        ++stats_.files;
    }

    {
        std::ofstream table(dir + "/block_table.cpp");
        if (!table) {
            error = "cannot write " + dir + "/block_table.cpp";
            return false;
        }
        table << "// Generated by arecomp. Do not edit.\n\n"
              << "#include \"blocks.hpp\"\n\n"
              << "namespace arecomp::generated {\n\n"
              << "namespace {\n"
              << "const BlockEntry kBlocks[] = {\n";
        std::set<u32> entry_addresses;
        for (const BasicBlock* block : blocks) entry_addresses.insert(block->start);
        std::size_t ordinary_count = 0;
        for (const BasicBlock* entry : blocks) {
            const BasicBlock& block = *entry;
            if (!block.expected_bytes.empty()) continue;
            const std::size_t entry_count = manifest_.options.emit_cycle_accounting
                ? block.instructions.size() : 1;
            for (std::size_t i = 0; i < entry_count; ++i) {
                const u32 pc = block.instructions[i].pc;
                if (i != 0 && !entry_addresses.insert(pc).second) continue;
                // Each entry depends on its own suffix of the instruction bytes.
                table << "    {" << hex(pc) << ", &" << block_symbol(block.start)
                      << ", " << (block.end - pc) << "},\n";
                ++ordinary_count;
            }
        }
        if (ordinary_count == 0) table << "    {0u, nullptr, 0u},\n";
        table << "};\n"
              << "} // namespace\n\n"
              << "void install_blocks(BlockTable& table) {\n"
              << "    table.build(kBlocks, " << ordinary_count << ");\n";
        for (const BasicBlock* block : blocks) {
            const auto& bytes = block->expected_bytes;
            if (bytes.empty()) continue;
            table << "    table.add_guarded(" << hex(block->start) << ", &"
                  << block_symbol(block->start, block->variant) << ", {\"";
            for (unsigned char byte : bytes) {
                char literal[5];
                std::snprintf(literal, sizeof literal, "\\x%02x", static_cast<unsigned>(byte));
                table << literal;
            }
            table << "\", " << bytes.size() << "});\n";
        }
        table << "}\n\n"
              << "} // namespace arecomp::generated\n";
    }

    if (fragment_sources) {
        const std::string path = dir + "/sources.cmake";
        std::ofstream sources(path);
        sources << "set(ARECOMP_FRAGMENT_SOURCES\n"
                << "  \"${CMAKE_CURRENT_LIST_DIR}/block_table.cpp\"\n";
        for (const auto& name : source_files)
            sources << "  \"${CMAKE_CURRENT_LIST_DIR}/" << name << "\"\n";
        sources << ")\n";
        sources.close();
        if (!sources) {
            error = "cannot write " + path;
            return false;
        }
    }
    return true;
}

} // namespace arecomp
