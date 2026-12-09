#pragma once

#include "race_car_motion.h"
#include "race_projectile_abi.hpp"

namespace xtr {
constexpr u32 car_motion_dispatch = 0x91633e, car_flight = 0x916360, car_land_bounce = 0x916398;
constexpr u32 car_spin = 0x91666e, car_reset_mode = 0x916700, car_traction = 0x916704;
constexpr u32 car_motion_propose = 0x916e5e, car_contact_dispatch = 0x916eb6;
constexpr u32 car_motion_commit = 0x916ecc, car_wall_sweep = 0x913a62;

inline bool dispatch_car_motion(M68kState& cpu, XtrEffectMemory memory) {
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

inline void update_car_flight(M68kState& cpu, XtrEffectMemory memory) {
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

inline void update_car_spin(M68kState& cpu, XtrEffectMemory memory) {
    cpu.d[4] = xtr_tick_car_spin(memory, cpu.a[4]);
    sem::sub<32>(cpu, cpu.d[4], 0x200);
    cpu.pc = cpu.n ? car_reset_mode : car_traction;
}

inline void reset_car_motion_mode(M68kState& cpu, XtrEffectMemory memory) {
    xtr_clear_car_mode(memory, cpu.a[4]);
    sem::logic_flags16(cpu, 0);
    cpu.pc = car_traction;
}

inline void dispatch_car_contact(M68kState& cpu, XtrEffectMemory memory) {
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
