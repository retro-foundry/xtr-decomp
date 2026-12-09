#pragma once

#include "race_item_contact.h"
#include "race_projectile_abi.hpp"

namespace xtr {
constexpr u32 item_contact_end = 0x914a16;

inline bool primary_item_contact(M68kState& cpu, XtrEffectMemory memory, u32 entry) {
    constexpr u32 load_count = 0x9145c4, resume = 0x914618;
    if (entry == load_count) {
        const auto* p = memory.memory(memory.context, 0x9047e4, 2);
        const u16 count = static_cast<u16>(u16(p[0]) << 8 | p[1]);
        effect_word(cpu.d[7], count);
        sem::logic_flags16(cpu, count);
        if (count & 0x8000u) {
            cpu.pc = item_contact_end;
            return true;
        }
    }
    const XtrPrimaryProbe probe{
        static_cast<u16>(cpu.d[2]), static_cast<u16>(cpu.d[3]),
        static_cast<u16>(cpu.d[4]), static_cast<u16>(cpu.a[3]),
    };
    XtrPrimaryContact contact{
        .sprite = entry == resume ? cpu.a[1] : static_cast<u32>(XTR_PRIMARY_CONTACT_BASE),
        .art = cpu.a[2], .x_squared = cpu.a[5], .distance = cpu.d[5], .radius_squared = cpu.d[6],
        .remaining = static_cast<u16>(cpu.d[7]), .extend = cpu.x != 0,
    };
    if (!xtr_scan_primary_contact(memory, probe, cpu.a[4], entry == resume, &contact))
        return false;
    cpu.a[1] = contact.sprite;
    cpu.a[2] = contact.art;
    cpu.a[5] = contact.x_squared;
    cpu.d[5] = contact.distance;
    cpu.d[6] = contact.radius_squared;
    effect_word(cpu.d[7], contact.remaining);
    cpu.x = contact.extend;
    switch (contact.flags) {
    case XTR_CONTACT_WORD: sem::logic_flags16(cpu, contact.flags_left); break;
    case XTR_CONTACT_COMPARE: sem::cmp<16>(cpu, contact.flags_left, contact.flags_right); break;
    case XTR_CONTACT_SUM: sem::add<16>(cpu, contact.flags_left, contact.flags_right); break;
    case XTR_CONTACT_UNCHANGED: break;
    }
    cpu.pc = contact.handler ? contact.handler : item_contact_end;
    return true;
}
}
