#pragma once

#include "native_callback.hpp"
#include "race_pause.h"

namespace xtr {
constexpr abi::u32 race_pause_stick_entry = 0x8ddd3c;
constexpr abi::u32 race_key_entry = 0x911dcc;
constexpr abi::u32 pause_open_entry = 0x91d494;
constexpr abi::u32 pause_colors_entry = 0x91d5a0;
constexpr abi::u32 pause_rebuild_entry = 0x91ae64;

inline void decode_pause_stick(abi::CallbackFrame& cpu, abi::u16 joystick) {
    cpu.d[0] = xtr_pause_stick(joystick);
    // ADDQ on a vertical branch or the final EOR on a horizontal branch.
    cpu.x = 0;
    abi::sem::logic_flags16(cpu, 1);
}

inline abi::u32 read_race_key(abi::CallbackFrame& cpu, XtrEffectMemory memory, abi::u16 joystick, bool fire) {
    const auto key = xtr_poll_race_key(memory, joystick, fire);
    cpu.d[0] = key.raw_key;
    if (key.used_stick) cpu.x = 0;
    if (key.routed) {
        cpu.a[0] = key.target;
        abi::sem::logic_flags32(cpu, key.target);
    } else {
        abi::sem::logic_flags16(cpu, 0);
    }
    return key.target;
}
}
