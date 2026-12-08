// MC68000 operand-dependent clock counts. Fixed instruction/EA costs remain
// in the decoder; generated code and the interpreter add these variable parts.
#pragma once
#include <bit>
#include "amiga_recomp/types.hpp"

namespace arecomp::timing {
// MC68000 multiplication timing: MULU counts set multiplier bits; MULS
// counts transitions in the multiplier with an implicit zero below bit 0.
inline u32 mulu_variable_clocks(u16 multiplier) noexcept {
    return 2u * static_cast<u32>(std::popcount(multiplier));
}
inline u32 muls_variable_clocks(u16 multiplier) noexcept {
    const auto transitions = static_cast<u16>(multiplier ^ (multiplier << 1));
    return 2u * static_cast<u32>(std::popcount(transitions));
}
} // namespace arecomp::timing
