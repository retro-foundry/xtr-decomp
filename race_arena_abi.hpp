#pragma once

#include "race_arena.h"
#include "race_projectile_abi.hpp"
#include "race_sfx.h"

namespace xtr {
inline bool clear_race_notice_strip(CallbackFrame& cpu, XtrEffectMemory memory) {
    if (!xtr_clear_race_notice_strip(memory, static_cast<u16>(cpu.d[7]))) return false;
    cpu.x = 0; // Rows minus two cannot borrow for a live strip.
    sem::logic_flags32(cpu, 0);
    return true;
}

inline bool update_race_edge_markers(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrRaceEdges edges{};
    if (!xtr_update_race_edge_markers(memory, static_cast<u16>(cpu.d[4]), &edges))
        return false;
    cpu.a[1] = edges.first;
    cpu.a[2] = edges.second;
    cpu.a[5] = edges.marker_cursor;
    cpu.d[0] = edges.stride;
    effect_word(cpu.d[1], edges.offset);
    effect_word(cpu.d[4], edges.marker_word);
    effect_word(cpu.d[7], 0xffff);
    cpu.x = edges.extend;
    sem::logic_flags<8>(cpu, edges.marker_word);
    return true;
}

inline bool finish_arena(CallbackFrame& cpu, XtrEffectMemory memory, bool& completed) {
    XtrArenaFinish finish{};
    if (!xtr_finish_arena(memory, &finish)) return false;
    completed = finish.finished;
    if (finish.finished) cpu.x = finish.extend;
    sem::logic_flags16(cpu, finish.previous_state);
    return true;
}

inline void queue_race_notice(CallbackFrame& cpu, XtrEffectMemory memory) {
    if (xtr_queue_race_notice(memory)) sem::logic_flags32(cpu, 0);
    else cpu.z = 1; // Disabled BTST changes only Z.
}

template<class Call, class Notice>
void settle_arena_hit(CallbackFrame& cpu, XtrEffectMemory memory, const XtrArenaAward& award,
                      u32 finish_return, Call call, Notice notice) {
    switch (award.credit) {
    case XTR_CREDIT_REGULAR_RACE:
        sem::logic_flags16(cpu, award.race_mode);
        return;
    case XTR_CREDIT_PROTECTED:
        sem::cmp16(cpu, 0xfffb, 0xfffb);
        return;
    case XTR_CREDIT_SELF:
        sem::cmp<32>(cpu, award.owner, award.owner);
        return;
    case XTR_CREDIT_CAP:
        effect_word(cpu.d[2], award.victim);
        sem::cmp<8>(cpu, 99, 99);
        return;
    default:
        break;
    }
    cpu.d[2] = (u32(award.victim) << 16) | award.total;
    sem::add<16>(cpu, static_cast<u16>(award.total - 1), 1);
    sem::cmp16(cpu, award.total, award.target);
    if (award.credit == XTR_CREDIT_WIN) {
        cpu.d[2] = (u32(award.total) << 16) | award.victim;
        sem::logic_flags32(cpu, cpu.d[2]);
        call(0x9134a0, finish_return);
        if (!cpu.z) {
            xtr_undo_arena_hit(memory, &award);
            sem::sub<16>(cpu, award.total, 1);
        }
    } else {
        effect_word(cpu.d[2], static_cast<u16>(sem::add<16>(cpu, award.total, 1)));
        sem::cmp16(cpu, cpu.d[2], award.target);
        if (award.credit == XTR_CREDIT_MATCH_POINT) notice(cpu, memory);
    }
}

template<class Call, class Notice = decltype(&queue_race_notice)>
void credit_arena_car_contact(CallbackFrame& cpu, XtrEffectMemory memory, bool self_higher, Call call,
                             Notice notice = queue_race_notice) {
    const auto owner = cpu.a[self_higher ? 4 : 1], victim = cpu.a[self_higher ? 1 : 4];
    const auto award = xtr_award_arena_hit(memory, owner, victim);
    settle_arena_hit(cpu, memory, award, self_higher ? 0x913f9a : 0x913e84, call, notice);
}
}
