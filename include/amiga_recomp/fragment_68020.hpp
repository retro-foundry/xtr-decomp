// Untimed 68020 data and stack accesses for fragments in ordinary guest RAM.
#pragma once

#include <limits>

#include "amiga_recomp/runtime.hpp"
#include "amiga_recomp/semantics.hpp"

namespace arecomp {

inline u16 read_ram16_68020(Runtime& rt, u32 addr) {
    if (!(addr & 1)) return rt.read16(addr);
    rt.check_fragment_cia_width(addr, 2);
    u16 value;
    if (rt.memory().try_device_unaligned_word_read(addr, value)) return value;
    const u16 high = rt.read8(addr);
    return static_cast<u16>((high << 8) | rt.read8(addr + 1));
}

inline u32 read_ram32_68020(Runtime& rt, u32 addr) {
    if (!(addr & 1)) return rt.read32(addr);
    rt.check_fragment_cia_width(addr, 4);
    u32 value;
    if (rt.memory().try_device_unaligned_long_read(addr, value)) return value;
    const u32 high = rt.read8(addr);
    const u32 middle = rt.read16(addr + 1);
    return (high << 24) | (middle << 8) | rt.read8(addr + 3);
}

inline void write_ram16_68020(Runtime& rt, u32 addr, u16 value) {
    if (!(addr & 1)) {
        rt.write16(addr, value);
        return;
    }
    rt.check_fragment_cia_width(addr, 2);
    if (rt.memory().try_device_unaligned_word_write(addr, value)) return;
    rt.write8(addr, static_cast<u8>(value >> 8));
    rt.write8(addr + 1, static_cast<u8>(value));
}

inline void write_ram32_68020(Runtime& rt, u32 addr, u32 value) {
    if (!(addr & 1)) {
        rt.write32(addr, value);
        return;
    }
    rt.check_fragment_cia_width(addr, 4);
    rt.write8(addr, static_cast<u8>(value >> 24));
    rt.write16(addr + 1, static_cast<u16>(value >> 8));
    rt.write8(addr + 3, static_cast<u8>(value));
}

inline void push_ram32_68020(Runtime& rt, M68kState& cpu, u32 value) {
    cpu.a[7] -= 4;
    write_ram32_68020(rt, cpu.a[7], value);
}

inline u32 pop_ram32_68020(Runtime& rt, M68kState& cpu) {
    const u32 value = read_ram32_68020(rt, cpu.a[7]);
    cpu.a[7] += 4;
    return value;
}

// Enter an accepted autovector from an untraced 68020 user or interrupt
// context. The caller supplies VBR and the post-instruction PC and owns
// IPL sampling, bus timing and states that need an additional fault frame.
inline u32 enter_autovector_ram_68020(Runtime& rt, M68kState& cpu,
                                     u8 level, u32 resume_pc, u32 vector_base) {
    if (!level || level > 7 || cpu.t1 || cpu.halted || (resume_pc & 1))
        throw FatalError{"unsupported 68020 autovector entry", resume_pc};

    const u32 vector_offset = vector_address(static_cast<u32>(Vector::Spurious) + level);
    const u32 vector = vector_base + vector_offset;
    const u32 stack = cpu.s ? cpu.a[7] : cpu.ssp;
    for (u32 offset = 1; offset <= 8; ++offset)
        if (!rt.memory().is_ram(stack - offset))
            throw FatalError{"68020 interrupt stack must be writable RAM", stack - offset};
    for (u32 offset = 0; offset < 4; ++offset)
        if (!rt.memory().host_ptr(vector + offset))
            throw FatalError{"68020 interrupt vector must be in mapped storage", vector + offset};

    const u16 old_sr = cpu.sr();
    cpu.set_sr(static_cast<u16>(old_sr | SR_S));
    cpu.a[7] -= 2;
    write_ram16_68020(rt, cpu.a[7], static_cast<u16>(vector_offset));
    push_ram32_68020(rt, cpu, resume_pc);
    cpu.a[7] -= 2;
    write_ram16_68020(rt, cpu.a[7], old_sr);
    cpu.int_mask = level;
    cpu.stopped = false;

    // The vector fetch follows stacking, including when the ranges alias.
    // An odd target requires a fault frame beyond this fragment's scope.
    const u32 target = read_ram32_68020(rt, vector) & rt.address_mask();
    if (target & 1) throw FatalError{"odd 68020 interrupt target", target};
    return target;
}

// Invoke after an instruction retires, with cpu.pc holding its successor and
// the IPL value sampled by the host for that retirement.
inline bool deliver_sampled_autovector_ram_68020(Runtime& rt, M68kState& cpu,
                                               u8 sampled_ipl, u32 vector_base) {
    if (sampled_ipl > 7) throw FatalError{"invalid sampled 68020 IPL", cpu.pc};
    if (sampled_ipl != 7 && sampled_ipl <= cpu.int_mask) return false;
    cpu.pc = enter_autovector_ram_68020(rt, cpu, sampled_ipl, cpu.pc, vector_base);
    return true;
}

enum class RteStop68020 {
    PrivilegeViolation,
    StackReadFault,
    UnsupportedFormat,
    UnsupportedStatus,
    OddReturnPc,
};

// The caller owns 68020 exception delivery and unsupported processor state.
// At this boundary SR, PC and both stack pointers still have their entry values.
struct RteBoundary68020 {
    RteStop68020 reason;
    u32 instruction_pc;
};

inline u32 rte_ram_68020(Runtime& rt, M68kState& cpu, u32 instruction_pc) {
    if (!cpu.s) throw RteBoundary68020{RteStop68020::PrivilegeViolation, instruction_pc};

    const u32 sp = cpu.a[7];
    u16 sr;
    u32 next;
    u16 format;
    try {
        sr = read_ram16_68020(rt, sp);
        next = read_ram32_68020(rt, sp + 2);
        format = read_ram16_68020(rt, sp + 6) >> 12;
    } catch (const GuestFault&) {
        throw RteBoundary68020{RteStop68020::StackReadFault, instruction_pc};
    }

    if (format != 0 && format != 2)
        throw RteBoundary68020{RteStop68020::UnsupportedFormat, instruction_pc};
    constexpr u16 master_bit = 0x1000;
    if (cpu.t1 || (sr & (master_bit | SR_T0 | SR_T1)))
        throw RteBoundary68020{RteStop68020::UnsupportedStatus, instruction_pc};
    if (next & 1)
        throw RteBoundary68020{RteStop68020::OddReturnPc, instruction_pc};

    cpu.a[7] += format == 0 ? 8 : 12;
    cpu.set_sr(sr);
    return next;
}

inline u64 multiply_long_68020(M68kState& cpu, u32 dst, u32 src,
                               bool signed_operands, bool wide_result) noexcept {
    const u64 product = signed_operands
        ? static_cast<u64>(static_cast<s64>(static_cast<s32>(dst)) * static_cast<s32>(src))
        : static_cast<u64>(dst) * src;
    const u32 low = static_cast<u32>(product);
    const bool low_negative = (low & 0x80000000u) != 0;
    const u32 expected_high = signed_operands && low_negative ? 0xffffffffu : 0u;
    cpu.n = wide_result ? (product >> 63) != 0 : low_negative;
    cpu.z = wide_result ? product == 0 : low == 0;
    cpu.v = !wide_result && (product >> 32) != expected_high;
    cpu.c = false;
    return product;
}

// The caller owns exception entry. Effective-address side effects and the
// pinned core's divide flags have already been applied at this boundary.
struct DivideByZero68020 {
    u32 instruction_pc;
    u32 resume_pc;
};

inline sem::DivResult divide_word_68020(M68kState& cpu, u32 dividend, u16 divisor,
                                       bool signed_operands) noexcept {
    if (divisor == 0) {
        const u16 high = static_cast<u16>(dividend >> 16);
        cpu.n = !signed_operands && (high & 0x8000u) != 0;
        cpu.z = signed_operands || high == 0;
        cpu.v = !signed_operands;
        cpu.c = false;
        return {.divide_by_zero = true};
    }
    if (!signed_operands) {
        // The pinned core retains C/Z and can set N on unsigned overflow.
        auto result = sem::divu(cpu, dividend, divisor);
        if (result.overflow && (dividend & 0x80000000u)) cpu.n = true;
        return result;
    }

    // Widen before division so the minimum 32-bit dividend divided by -1
    // reaches the overflow branch without overflowing the host quotient.
    const s64 numerator = static_cast<s32>(dividend);
    const s64 denominator = static_cast<s16>(divisor);
    const s64 quotient = numerator / denominator;
    const u16 packed_quotient = static_cast<u16>(quotient);
    if (quotient < std::numeric_limits<s16>::min() || quotient > std::numeric_limits<s16>::max()) {
        const s64 magnitude = quotient < 0 ? -quotient : quotient;
        const u8 low_byte = static_cast<u8>(magnitude);
        cpu.n = magnitude < 0x10000 && (low_byte & 0x80u) != 0;
        cpu.z = magnitude < 0x10000 && low_byte == 0;
        cpu.v = true;
        cpu.c = false;
        return {.overflow = true};
    }
    const u16 remainder = static_cast<u16>(numerator % denominator);
    sem::logic_flags16(cpu, packed_quotient);
    return {(static_cast<u32>(remainder) << 16) | packed_quotient};
}

enum class LongDivideStatus { Complete, Overflow, DivideByZero };

struct LongDivideResult {
    LongDivideStatus status;
    u32 quotient = 0;
    u32 remainder = 0;
};

inline LongDivideResult divide_long_68020(M68kState& cpu, u32 low, u32 high, u32 divisor,
                                         bool signed_operands, bool wide_dividend) noexcept {
    cpu.c = false;
    const s32 signed_low = static_cast<s32>(low);
    const s32 signed_high = static_cast<s32>(high);
    const s32 signed_divisor = static_cast<s32>(divisor);
    if (divisor == 0) {
        // Preserve the pinned MC68020 core's result for undefined flags.
        cpu.n = !signed_operands && signed_low < 0;
        cpu.z = signed_operands || low == 0;
        if (!signed_operands) cpu.v = true;
        return {LongDivideStatus::DivideByZero};
    }

    const u64 bits = wide_dividend ? (static_cast<u64>(high) << 32) | low : low;
    LongDivideResult result{LongDivideStatus::Overflow};
    if (signed_operands) {
        const s64 dividend = wide_dividend ? static_cast<s64>(bits) : signed_low;
        if (dividend != std::numeric_limits<s64>::min() || signed_divisor != -1) {
            const s64 quotient = dividend / signed_divisor;
            if (quotient >= std::numeric_limits<s32>::min() &&
                quotient <= std::numeric_limits<s32>::max()) {
                result = {LongDivideStatus::Complete, static_cast<u32>(quotient),
                          static_cast<u32>(dividend % signed_divisor)};
            }
        }
    } else {
        const u64 quotient = bits / divisor;
        if (quotient <= std::numeric_limits<u32>::max()) {
            result = {LongDivideStatus::Complete, static_cast<u32>(quotient),
                      static_cast<u32>(bits % divisor)};
        }
    }

    cpu.v = result.status == LongDivideStatus::Overflow;
    if (!cpu.v) {
        cpu.n = (result.quotient & 0x80000000u) != 0;
        cpu.z = result.quotient == 0;
    } else if (!signed_operands || !wide_dividend) {
        cpu.n = signed_low < 0;
        cpu.z = low == 0;
    } else {
        // Long signed overflow N/Z are undefined by the processor manual.
        // These are the pinned A1200 core's low/high dividend rules.
        const bool negative_high_above_divisor =
            signed_high < 0 && signed_divisor < 0 && signed_high > signed_divisor;
        cpu.z = high == 0 || (!negative_high_above_divisor && low == 0);
        cpu.n = !cpu.z && !negative_high_above_divisor && ((signed_low < 0) != (signed_high < 0));
    }
    return result;
}

inline u16 unpack_bcd_68020(u8 packed, u16 adjustment) noexcept {
    const unsigned digits = (static_cast<unsigned>(packed & 0xf0u) << 4) | (packed & 0x0fu);
    return static_cast<u16>(digits + adjustment);
}

inline u8 pack_bcd_68020(u16 unpacked, u16 adjustment) noexcept {
    const auto adjusted = static_cast<u16>(unpacked + adjustment);
    return static_cast<u8>(((adjusted >> 4) & 0xf0) | (adjusted & 0x0f));
}

inline u8 abcd_68020(M68kState& cpu, u8 dst, u8 src) noexcept {
    const unsigned low = (src & 0xfu) + (dst & 0xfu) + (cpu.x ? 1u : 0u);
    const unsigned corrected = (src & 0xf0u) + (dst & 0xf0u) + low + (low > 9 ? 6u : 0u);
    cpu.c = cpu.x = (corrected & 0x3f0u) > 0x90u;
    const auto result = static_cast<u8>(corrected + (cpu.c ? 0x60u : 0u));
    cpu.z = cpu.z && result == 0;
    cpu.n = (result & 0x80u) != 0;
    cpu.v = false;
    return result;
}

} // namespace arecomp
