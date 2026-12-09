#pragma once

#include "race_extra_view.h"
#include "race_car_motion_abi.hpp"

namespace xtr {
constexpr u32 extra_view_entry = 0x917120, car_frame_progress = 0x91710e, race_progress = 0x91758a;
constexpr u32 extra_view_setup = 0x919a3e, race_roster_setup = 0x919ace;

inline bool update_extra_view(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrExtraView view{};
    if (!xtr_update_extra_view(memory, &view)) return false;
    cpu.a[0] = memory.vectors;
    cpu.a[1] = XTR_EXTRA_VIEW_RECORD;
    cpu.a[2] = XTR_EXTRA_VIEW_CONFIG;
    cpu.a[4] = view.source;
    effect_word(cpu.d[6], view.mode);

    if (view.mode & 0x8000u) {
        const auto& follow = view.follow;
        cpu.d[0] = follow.rear_x;
        cpu.d[1] = follow.rear_z;
        cpu.d[2] = follow.z_vector;
        cpu.d[3] = follow.x_vector;
        effect_word(cpu.d[4], follow.distance);
        effect_word(cpu.d[5], follow.yaw);
        cpu.x = follow.extend;
        sem::logic_flags32(cpu, follow.travel_heading);
    } else {
        const auto& fixed = view.trackside;
        cpu.a[3] = fixed.points;
        cpu.d[0] = fixed.last_distance;
        cpu.d[1] = fixed.last_z_squared;
        cpu.d[4] = fixed.best_distance;
        effect_word(cpu.d[2], fixed.dz);
        effect_word(cpu.d[3], fixed.dz);
        effect_word(cpu.d[4], fixed.dx);
        effect_word(cpu.d[5], fixed.point);
        effect_word(cpu.d[6], fixed.point);
        effect_word(cpu.d[7], fixed.count);
        if (fixed.dx && fixed.dz) {
            cpu.a[0] = memory.angles + static_cast<u32>(fixed.lookup.offset);
            cpu.d[0] = fixed.lookup.scaled_sample;
            cpu.d[1] = fixed.lookup.leading_zeros;
            cpu.d[2] = fixed.lookup.shift;
            effect_word(cpu.d[3], fixed.lookup.quadrant);
        } else if (fixed.dz) {
            cpu.d[0] = 0;
        }
        effect_word(cpu.d[0], static_cast<u16>(2u * fixed.x));
        effect_word(cpu.d[1], static_cast<u16>(2u * fixed.z));
        cpu.x = (fixed.z & 0x8000u) != 0;
        sem::logic_flags16(cpu, cpu.d[1]);
    }
    return true;
}

inline bool prepare_extra_view(CallbackFrame& cpu, XtrEffectMemory memory) {
    const auto views = xtr_prepare_extra_view(memory);
    cpu.a[4] = XTR_EXTRA_VIEW_CONFIG;
    sem::cmp<16>(cpu, views, XTR_RACE_MAX_LOCAL_VIEWS);
    if (views != XTR_RACE_MAX_LOCAL_VIEWS) {
        cpu.a[3] = XTR_PRIMARY_CAR;
        if (!update_extra_view(cpu, memory)) return false;
    }
    cpu.pc = race_roster_setup;
    return true;
}

inline CarFrameStatus finish_car_frame(CallbackFrame& cpu, XtrEffectMemory memory) {
    if (cpu.pc == car_frame_end && xtr_extra_view_enabled(memory) && !update_extra_view(cpu, memory))
        return CarFrameStatus::error;
    const auto checkpoints = xtr_race_checkpoint_count(memory);
    sem::logic_flags16(cpu, checkpoints);
    if (!checkpoints) {
        cpu.a[6] = 0xdff000; // Compatibility token at the translated caller boundary.
        return CarFrameStatus::finished;
    }
    cpu.pc = race_progress;
    return CarFrameStatus::running;
}
}
