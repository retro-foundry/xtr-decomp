#pragma once

#include "native_callback.hpp"
#include "race_projectile_pool.h"

#include "race_weapon_step.h"

// The remaining C++ contact handlers reuse the native effect operations.
namespace xtr {
using abi::CallbackFrame;
using abi::u16;
using abi::u32;
namespace sem = abi::sem;

inline void effect_word(u32& reg, u16 value) {
    reg = (reg & 0xffff0000u) | value;
}

template<class Apply>
inline bool apply_contact_effect(CallbackFrame& cpu, Apply apply) {
#ifdef XTR_REFERENCE_CALLBACKS
    XtrCallbackState frame{};
    for (unsigned i = 0; i < 8; ++i) {
        frame.d[i] = cpu.d[i];
        frame.a[i] = cpu.a[i];
    }
    frame.pc = cpu.pc;
    xtr_callback_set_flags(&frame, cpu.ccr());
    const bool valid = apply(&frame);
    for (unsigned i = 0; i < 8; ++i) {
        cpu.d[i] = frame.d[i];
        cpu.a[i] = frame.a[i];
    }
    cpu.pc = frame.pc;
    cpu.set_ccr(xtr_callback_flags(&frame));
    return valid;
#else
    return apply(&cpu);
#endif
}

inline bool spawn_projectile_effect(CallbackFrame& cpu, XtrEffectMemory memory, u32 entry) {
    return apply_contact_effect(cpu, [&](auto* frame) { return xtr_projectile_spawn(frame, memory, entry); });
}

inline bool trigger_car_wreck(CallbackFrame& cpu, XtrEffectMemory memory) {
    return apply_contact_effect(cpu, [&](auto* frame) { return xtr_projectile_wreck(frame, memory); });
}

inline bool break_track_sprite(CallbackFrame& cpu, XtrEffectMemory memory, bool fade) {
    const u32 entry = fade ? XTR_PROJECTILE_TRACK_FADE : XTR_PROJECTILE_TRACK_DEBRIS;
    return apply_contact_effect(cpu, [&](auto* frame) { return xtr_projectile_action(frame, memory, entry); });
}
}
