// 68020 bit-field data semantics for CPU fragments in ordinary RAM.
#pragma once

#include <bit>

#include "amiga_recomp/cpu_state.hpp"

namespace arecomp::sem {
namespace bit_field_detail {

constexpr unsigned width(u32 operand) noexcept {
    return ((operand - 1u) & 31u) + 1u;
}

constexpr u32 mask(unsigned bits) noexcept {
    return 0xffffffffu >> (32u - bits);
}

inline void flags(M68kState& cpu, u32 field, unsigned bits) noexcept {
    cpu.n = (field >> (bits - 1u)) != 0;
    cpu.z = field == 0;
    cpu.v = cpu.c = 0;
}

struct MemoryWindow {
    u32 address;
    unsigned count;
    unsigned trailing_bits;
};

constexpr MemoryWindow memory_window(u32 base, u32 offset, unsigned bits) noexcept {
    const unsigned start = offset & 7u;
    // Floor division keeps bit -1 in the preceding byte, at bit position 7.
    const auto displacement = (static_cast<s64>(static_cast<s32>(offset)) - start) / 8;
    const unsigned count = (start + bits + 7u) / 8u;
    return {base + static_cast<u32>(displacement), count, count * 8u - start - bits};
}

template <typename Memory>
u64 read_window(Memory& memory, MemoryWindow window) {
    u64 value = 0;
    for (unsigned i = 0; i < window.count; ++i)
        value = (value << 8) | memory.read8(window.address + i);
    return value;
}

} // namespace bit_field_detail

inline u32 bfextu_register(M68kState& cpu, u32 value, u32 offset, u32 width) noexcept {
    const unsigned bits = bit_field_detail::width(width);
    const u32 field = std::rotl(value, static_cast<int>(offset & 31u)) >> (32u - bits);
    bit_field_detail::flags(cpu, field, bits);
    return field;
}

inline u32 bfffo_register(M68kState& cpu, u32 value, u32 offset, u32 width) noexcept {
    const unsigned bits = bit_field_detail::width(width);
    const u32 field = bfextu_register(cpu, value, offset, width);
    // The selected bit wraps through Dn. Its returned offset does not wrap.
    return offset + (field ? std::countl_zero(field << (32u - bits)) : bits);
}

inline void bfins_register(M68kState& cpu, u32& destination, u32 source,
                           u32 offset, u32 width) noexcept {
    const unsigned bits = bit_field_detail::width(width);
    const u32 mask = bit_field_detail::mask(bits);
    const u32 inserted = source & mask;
    const unsigned shift = 32u - bits;
    const int rotation = static_cast<int>(offset & 31u);
    const u32 rotated = std::rotl(destination, rotation);
    destination = std::rotr((rotated & ~(mask << shift)) | (inserted << shift), rotation);
    bit_field_detail::flags(cpu, inserted, bits);
}

template <typename Memory>
u32 bfextu_memory(M68kState& cpu, Memory& memory, u32 address, u32 offset, u32 width) {
    const unsigned bits = bit_field_detail::width(width);
    const auto window = bit_field_detail::memory_window(address, offset, bits);
    const u64 value = bit_field_detail::read_window(memory, window);
    const u32 field = static_cast<u32>(value >> window.trailing_bits) & bit_field_detail::mask(bits);
    bit_field_detail::flags(cpu, field, bits);
    return field;
}

template <typename Memory>
void bfins_memory(M68kState& cpu, Memory& memory, u32 address, u32 source,
                  u32 offset, u32 width) {
    const unsigned bits = bit_field_detail::width(width);
    const auto window = bit_field_detail::memory_window(address, offset, bits);
    const u32 mask = bit_field_detail::mask(bits);
    const u32 inserted = source & mask;
    const u64 value = bit_field_detail::read_window(memory, window);
    const u64 shifted_mask = static_cast<u64>(mask) << window.trailing_bits;
    const u64 changed = (value & ~shifted_mask) | (static_cast<u64>(inserted) << window.trailing_bits);
    for (unsigned i = 0; i < window.count; ++i) {
        const unsigned shift = (window.count - i - 1u) * 8u;
        memory.write8(window.address + i, static_cast<u8>(changed >> shift));
    }
    bit_field_detail::flags(cpu, inserted, bits);
}

} // namespace arecomp::sem
