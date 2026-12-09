#pragma once

#include "race_car_motion.h"
#include "race_projectile_abi.hpp"

namespace xtr {
constexpr u32 car_motion_dispatch = 0x91633e, car_flight = 0x916360, car_land_bounce = 0x916398;
constexpr u32 car_spin = 0x91666e, car_reset_mode = 0x916700, car_traction = 0x916704;
constexpr u32 car_motion_propose = 0x916e5e, car_contact_dispatch = 0x916eb6;
constexpr u32 car_motion_commit = 0x916ecc, car_wall_sweep = 0x913a62;
constexpr u32 car_frame_start = 0x915224, car_driver_start = 0x915244, car_driver_end = 0x91703a;
constexpr u32 car_frame_end = 0x917100, car_roster = 0x8e16da, car_bytes = 0xe2;

enum class CarFrameStatus { error, finished, running };

inline CarFrameStatus begin_car_frame(CallbackFrame& cpu, XtrEffectMemory memory) {
    XtrCarFrame frame{};
    if (!xtr_begin_car_frame(memory, &frame)) return CarFrameStatus::error;
    if (frame.finish_request == 1) {
        sem::cmp<16>(cpu, frame.finish_request, 1);
        return CarFrameStatus::finished;
    }
    cpu.a[4] = car_roster;
    effect_word(cpu.d[7], sem::sub<16>(cpu, frame.drivers, 1));
    cpu.pc = car_driver_start;
    return CarFrameStatus::running;
}

inline bool prepare_car_driver(CallbackFrame& cpu, XtrEffectMemory memory) {
    constexpr u32 entries[] = {0x915646, 0x9152a4, 0x915304, 0x915362, 0x91548a,
                               0x91554a, 0x9153fa, 0x9154ea, 0x9155a8, 0x916246};
    XtrCarDriverStep step{};
    if (!xtr_prepare_car_driver(memory, cpu.a[4], static_cast<u16>(cpu.d[7]), &step)) return false;
    cpu.d[6] = step.suppress_controls ? 0 : (cpu.d[6] & 0xffffff00u) | step.controls;
    effect_word(cpu.d[3], step.controls & 15u);
    if (step.mode == 12) sem::cmp<16>(cpu, step.clearance, 3);
    else sem::cmp<16>(cpu, step.mode, 12);
    cpu.pc = entries[step.command];
    return true;
}

inline void finish_car_driver(CallbackFrame& cpu, XtrEffectMemory memory, u32 saved_count) {
    const auto lap = xtr_tick_car_lap_clock(memory, cpu.a[4]);
    cpu.d[7] = saved_count;
    sem::logic_flags16(cpu, lap.lap);
    if (lap.lap) {
        sem::logic_flags16(cpu, lap.finished);
        if (!lap.finished) {
            const auto time = sem::add<16>(cpu, lap.clock, 2);
            if (time & 0x8000u) sem::logic_flags16(cpu, 0xfffc);
        }
    }
    cpu.a[4] += car_bytes;
    const auto remaining = static_cast<u16>(saved_count - 1u);
    effect_word(cpu.d[7], remaining);
    cpu.pc = remaining != 0xffff ? car_driver_start : car_frame_end;
}

inline bool dispatch_car_motion(CallbackFrame& cpu, XtrEffectMemory memory) {
    constexpr u32 entry[] = {car_traction, 0x9166e8, car_spin, car_flight, 0x916524, 0x9166f4,
                             0x916638, 0x9164a4, 0x9166b0, 0x9163d2};
    const auto offset = sem::sub<16>(cpu, 0, cpu.d[0]);
    const auto motion = xtr_begin_car_motion(memory, cpu.a[4], offset);
    if (motion.phase >= XTR_CAR_INVALID_PHASE) return false;
    cpu.d[0] = motion.x;
    cpu.d[1] = motion.z;
    effect_word(cpu.d[4], motion.mode);
    sem::logic_flags16(cpu, motion.mode);
    cpu.pc = entry[motion.phase];
    if (motion.mode) cpu.a[1] = cpu.pc;
    return true;
}

inline void update_car_flight(CallbackFrame& cpu, XtrEffectMemory memory) {
    const auto flight = xtr_tick_car_flight(memory, cpu.a[4], cpu.pc == car_land_bounce);
    cpu.x = flight.extend;
    switch (flight.step) {
    case XTR_FLIGHT_TRACTION:
        effect_word(cpu.d[4], flight.height);
        sem::cmp<16>(cpu, flight.height, 3);
        cpu.pc = car_traction;
        break;
    case XTR_FLIGHT_GLIDE: case XTR_FLIGHT_BOUNCE:
        effect_word(cpu.d[4], flight.speed);
        effect_word(cpu.d[5], flight.heading);
        sem::logic_flags16(cpu, flight.step == XTR_FLIGHT_BOUNCE ? 0xffff : flight.heading);
        cpu.pc = car_motion_propose;
        break;
    case XTR_FLIGHT_LANDED: case XTR_FLIGHT_SETTLED:
        effect_word(cpu.d[4], flight.step == XTR_FLIGHT_LANDED ? flight.height : 0);
        sem::logic_flags16(cpu, flight.step == XTR_FLIGHT_LANDED ? flight.landing_phase : 0);
        if (flight.step == XTR_FLIGHT_SETTLED) cpu.c = flight.extend;
        cpu.pc = car_reset_mode;
        break;
    }
}

inline void update_car_spin(CallbackFrame& cpu, XtrEffectMemory memory) {
    cpu.d[4] = xtr_tick_car_spin(memory, cpu.a[4]);
    sem::sub<32>(cpu, cpu.d[4], 0x200);
    cpu.pc = cpu.n ? car_reset_mode : car_traction;
}

inline void reset_car_motion_mode(CallbackFrame& cpu, XtrEffectMemory memory) {
    xtr_clear_car_mode(memory, cpu.a[4]);
    sem::logic_flags16(cpu, 0);
    cpu.pc = car_traction;
}

inline void dispatch_car_contact(CallbackFrame& cpu, XtrEffectMemory memory) {
    const auto ticks = xtr_car_contact_window(memory, cpu.a[4]);
    sem::logic_flags16(cpu, ticks);
    if (!ticks) {
        set_quiet_wreck_mode(cpu, memory);
        cpu.pc = car_motion_commit;
    } else {
        cpu.a[6] = 0;
        cpu.pc = car_wall_sweep;
    }
}
}
