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

inline bool raise_primary_debris(M68kState& cpu, XtrEffectMemory memory) {
    XtrEffectSpawn spawn{};
    u16 speed{};
    if (!xtr_raise_primary_debris(memory, cpu.a[1], cpu.a[4], &spawn, &speed)) return false;
    cpu.a[1] = spawn.controller;
    cpu.a[5] = spawn.sprite;
    effect_word(cpu.d[2], static_cast<u16>((speed >> 4) | ((speed & 0x8000u) ? 0xf000u : 0u)));
    cpu.x = (speed & 8u) != 0;
    sem::logic_flags16(cpu, 0);
    return true;
}

struct ItemHitRoute {
    XtrItemHitKind kind;
    u32 warning_return, finish_return;
};

inline ItemHitRoute item_hit_route(u32 entry) {
    switch (entry) {
    case 0x914666: return {XTR_HIT_BURST, 0x9146dc, 0x9146e8};
    case 0x914702: return {XTR_HIT_SHORT_BURST, 0x914778, 0x914784};
    case 0x91479e: return {XTR_HIT_GROUNDED, 0, 0};
    case 0x9147e8: return {XTR_HIT_CAR_LINK, 0x914844, 0x914850};
    case 0x91486a: return {XTR_HIT_BURST, 0x9148e0, 0x9148ec};
    case 0x914906: return {XTR_HIT_PLANTED, 0x914984, 0x914990};
    default: return {XTR_HIT_BURST, 0, 0};
    }
}

template<class Call>
bool primary_item_response(M68kState& cpu, XtrEffectMemory memory, u32 entry, Call call) {
    const auto route = item_hit_route(entry);
    XtrItemHit hit{};
    xtr_begin_item_hit(memory, cpu.a[4], cpu.a[1], route.kind, &hit);
    cpu.pc = item_contact_end;
    if (route.kind == XTR_HIT_GROUNDED) {
        if (hit.declined) {
            sem::logic_flags16(cpu, hit.arming);
            cpu.pc = 0x914618;
            return true;
        }
        if (!raise_primary_debris(cpu, memory)) return false;
        if (xtr_apply_grounded_item_hit(memory, cpu.a[4])) {
            cpu.d[2] = cpu.d[0];
            cpu.d[4] = arecomp::sign_extend_16(cpu.d[4]);
            cpu.d[5] = arecomp::sign_extend_16(cpu.d[5]);
            cpu.x = 0;
            sem::logic_flags32(cpu, cpu.d[0]);
        } else {
            sem::cmp16(cpu, 0xfffb, 0xfffb);
        }
        return true;
    }

    cpu.a[5] = hit.owner;
    if (route.kind != XTR_HIT_CAR_LINK) {
        cpu.a[2] = hit.projectile;
        if (hit.declined) {
            sem::logic_flags16(cpu, hit.arming);
            cpu.pc = 0x914618;
            return true;
        }
        sem::sub<16>(cpu, hit.projectile_last, 1);
    }
    if (hit.credit >= XTR_CREDIT_CAP) effect_word(cpu.d[2], hit.victim);
    if (hit.credit >= XTR_CREDIT_AWARDED) {
        cpu.d[2] = (u32(hit.victim) << 16) | hit.total;
        sem::add<16>(cpu, static_cast<u16>(hit.total - 1), 1);
        sem::cmp16(cpu, hit.total, hit.target);
        if (hit.credit == XTR_CREDIT_WIN) {
            cpu.d[2] = (u32(hit.total) << 16) | hit.victim;
            sem::logic_flags32(cpu, cpu.d[2]);
            call(0x9134a0, route.finish_return);
            if (!cpu.z) {
                xtr_undo_item_credit(memory, &hit);
                sem::sub<16>(cpu, hit.total, 1);
            }
        } else {
            effect_word(cpu.d[2], static_cast<u16>(sem::add<16>(cpu, hit.total, 1)));
            sem::cmp16(cpu, cpu.d[2], hit.target);
            if (hit.credit == XTR_CREDIT_MATCH_POINT) {
                const auto saved = cpu;
                call(0x91fd88, route.warning_return);
                for (unsigned i = 0; i < 8; ++i) {
                    cpu.d[i] = saved.d[i];
                    cpu.a[i] = saved.a[i];
                }
            }
        }
    }
    if (!spawn_projectile_effect(cpu, memory, route.kind == XTR_HIT_SHORT_BURST ? 0x914dda : 0x914cfc))
        return false;
    if (!trigger_car_wreck(cpu, memory))
        return false;
    cpu.pc = item_contact_end;
    return true;
}
}
