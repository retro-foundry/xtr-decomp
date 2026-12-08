// The two 8520 CIAs (AMIGA_RECOMP.md 24).
//
// Games use these for timers, the joystick fire buttons, the keyboard line and
// floppy control. CIA-A raises level 2 (PORTS), CIA-B level 6 (EXTER).

#include "amiga_recomp/chipset.hpp"

#include <limits>

namespace arecomp {

CiaByteWait a1200_cia_byte_wait(MasterTick request_time) noexcept {
    constexpr u32 period = kCiaTicksPerColourClock * kCpuCyclesPerColourClock;
    constexpr u32 sync = 4, setup = 6, hold = 6;
    const auto phase = static_cast<u32>(request_time % period);
    return {(sync + period - phase) % period + setup, hold};
}

namespace {

void check_a1200_cia_lane(const GuestMemory& memory, u32 address) {
    const u32 lane = (address & memory.address_mask()) & 0xfff0ffu;
    if ((lane != 0xbfe001u && lane != 0xbfd000u) || memory.kind_of(address) != RegionKind::Cia)
        throw FatalError{"unsupported A1200 CIA byte lane", address};
}

CiaByteWait checked_cia_wait(MasterTick time, u32 address) {
    const auto wait = a1200_cia_byte_wait(time);
    if (time > std::numeric_limits<MasterTick>::max() -
               wait.before_data - wait.after_data - kCpuCyclesPerColourClock)
        throw FatalError{"invalid A1200 CIA bus clock", address};
    return wait;
}

u32 checked_cia_request_gap(const A1200CiaByteRequest& request, MasterTick current) {
    if (request.time < current || request.time - current > std::numeric_limits<u32>::max())
        throw FatalError{"invalid A1200 CIA byte request time", request.address};
    return static_cast<u32>(request.time - current);
}

} // namespace

CiaByteWait Chipset::begin_a1200_cia_byte(M68kState& cpu, u32 address) {
    check_a1200_cia_lane(runtime_.memory(), address);
    if (runtime_.hardware() != this || cpu.cycles < now_)
        throw FatalError{"invalid A1200 CIA bus clock", address};
    const auto wait = checked_cia_wait(cpu.cycles, address);
    runtime_.advance_cpu_cycles(cpu, wait.before_data);
    return wait;
}

u8 Chipset::read_a1200_cia_byte(M68kState& cpu, u32 address) {
    const auto wait = begin_a1200_cia_byte(cpu, address);
    const u8 value = runtime_.memory().read8(address);
    runtime_.advance_cpu_cycles(cpu, wait.after_data);
    return value;
}

void Chipset::write_a1200_cia_byte(M68kState& cpu, u32 address, u8 value) {
    const auto wait = begin_a1200_cia_byte(cpu, address);
    runtime_.memory().write8(address, value);
    runtime_.advance_cpu_cycles(cpu, wait.after_data);
}

void Chipset::step_a1200_cia_fragment(M68kState& cpu, std::span<const A1200CiaByteRequest> requests) {
    if (runtime_.cia_fragment_ || runtime_.hardware() != this || cpu.cycles < now_ ||
        cpu.halted || cpu.stopped || runtime_.config().force_interpreter ||
        !runtime_.blocks().find(cpu.pc))
        throw FatalError{"invalid A1200 CIA fragment context", cpu.pc};

    MasterTick available = cpu.cycles;
    for (const auto& request : requests) {
        check_a1200_cia_lane(runtime_.memory(), request.address);
        (void)checked_cia_request_gap(request, available);
        const auto wait = checked_cia_wait(request.time, request.address);
        available = request.time + wait.before_data + wait.after_data;
    }

    Runtime::CiaFragmentContext ctx{*this, cpu, requests};
    runtime_.cia_fragment_ = &ctx;
    try {
        runtime_.step_block(cpu);
    } catch (...) {
        runtime_.cia_fragment_ = nullptr;
        throw;
    }
    runtime_.cia_fragment_ = nullptr;
    if (!ctx.requests.empty())
        throw FatalError{"unused A1200 CIA byte request", ctx.requests.front().address};
}

Runtime::CiaFragmentContext& Runtime::begin_scheduled_cia(u32 address, bool write) {
    auto& ctx = *cia_fragment_;
    if (ctx.requests.empty())
        throw FatalError{"unscheduled A1200 CIA byte access", address};
    const auto request = ctx.requests.front();
    if (((request.address ^ address) & address_mask()) != 0 || request.write != write)
        throw FatalError{"A1200 CIA byte request mismatch", address};
    advance_cpu_cycles(ctx.cpu, checked_cia_request_gap(request, ctx.cpu.cycles));
    ctx.requests = ctx.requests.subspan(1);
    return ctx;
}

u8 Runtime::read_scheduled_cia(u32 address) {
    auto& ctx = begin_scheduled_cia(address, false);
    return ctx.chipset.read_a1200_cia_byte(ctx.cpu, address);
}

void Runtime::write_scheduled_cia(u32 address, u8 value) {
    auto& ctx = begin_scheduled_cia(address, true);
    ctx.chipset.write_a1200_cia_byte(ctx.cpu, address, value);
}

bool Chipset::import_quiescent_original_cias(const std::vector<u8>& a,
                                          const std::vector<u8>& b,
                                          const std::vector<u8>& keyboard) {
    if (now_ != 0 || frames_ != 0 || cia_divider_ != 0 || cia_paula_pending_ != 0 ||
        !key_queue_.empty() || key_in_flight_) return false;
    // KEYB v1: no caps-lock/power-up or lost-sync handshake to reconstruct.
    if (keyboard.size() != 15 || keyboard[7] != 1 || keyboard[8] != 3) return false;
    for (unsigned i : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 9u, 10u, 11u, 13u, 14u})
        if (keyboard[i]) return false;
    auto decode = [](const std::vector<u8>& raw, Cia& c) {
        if (raw.size() != 49 || raw[11] || raw[13] || raw[27] & ~3u ||
            raw[28] || raw[29] || raw[30] || raw[31] != 1 ||
            raw[14] & 0xd1u || raw[15] & 0x11u || raw[16] & ~0x1fu ||
            raw[32] & ~0x9fu) return false;
        // Timer pipelines, load delays and both E-clock phase fields must be
        // represented explicitly before any nonzero value can be imported.
        for (unsigned i = 33; i < 49; ++i) if (raw[i]) return false;
        const auto le16 = [&](unsigned i) { return static_cast<u16>(raw[i] | raw[i+1] << 8); };
        const auto le24 = [&](unsigned i) { return static_cast<u32>(raw[i] | raw[i+1] << 8 | raw[i+2] << 16); };
        c.pra = raw[0]; c.prb = raw[1]; c.ddra = raw[2]; c.ddrb = raw[3];
        c.timer_a = static_cast<u16>(raw[4] << 8 | raw[5]);
        c.timer_b = static_cast<u16>(raw[6] << 8 | raw[7]);
        c.tod = le24(8); c.cra = raw[14]; c.crb = raw[15];
        c.icr_mask = raw[16]; c.latch_a = le16(17); c.latch_b = le16(19);
        c.tod_latch = le24(21); c.tod_alarm = le24(24);
        c.tod_latched = (raw[27] & 1) != 0; c.tod_running = (raw[27] & 2) != 0;
        c.icr_data = raw[32] & 0x1f; c.irq = (raw[32] & 0x80) != 0;
        return true;
    };
    Cia imported_a, imported_b;
    if (!decode(a, imported_a) || !decode(b, imported_b) || b[12] != 0 ||
        a[12] != keyboard[12]) return false;
    cia_a_ = imported_a;
    cia_b_ = imported_b;
    cia_a_sdr_ = a[12];
    return true;
}

namespace {

enum : u32 {
    CIA_PRA = 0x0, CIA_PRB = 0x1, CIA_DDRA = 0x2, CIA_DDRB = 0x3,
    CIA_TALO = 0x4, CIA_TAHI = 0x5, CIA_TBLO = 0x6, CIA_TBHI = 0x7,
    CIA_TODLOW = 0x8, CIA_TODMID = 0x9, CIA_TODHI = 0xa,
    CIA_SDR = 0xc, CIA_ICR = 0xd, CIA_CRA = 0xe, CIA_CRB = 0xf,
};

enum : u8 {
    ICR_TA = 0x01,
    ICR_TB = 0x02,
    ICR_ALRM = 0x04,
    ICR_SP = 0x08,
    ICR_FLG = 0x10,
    ICR_SET = 0x80,
    ICR_IR = 0x80,   // in a read, "an interrupt is pending"
};

enum : u8 {
    CR_START = 0x01,
    CR_PBON = 0x02,
    CR_OUTMODE = 0x04,
    CR_RUNMODE = 0x08,   // one-shot when set
    CR_LOAD = 0x10,
    CR_CNT = 0x20,
    CR_COUNT_A = 0x40,
};

// Deferred actions advance independently. Each action occupies one nibble
// whose low bit fires on the next E-clock, as in the reference CIA timer.
constexpr u32 LoadTimer = 0x00000001;
constexpr u32 DelayStopAtZero = 0x00000100;
constexpr u32 StopAndInterrupt = 0x00010000;
constexpr u32 HoldOneShot = 0x01000000;
constexpr u32 ReloadZeroWithoutInterrupt = 0x10000000;

} // namespace

u8 Chipset::cia_read(Cia& cia, u32 index, bool is_a) {
    switch (index) {
    case CIA_PRA:
        // CIA-A port A carries the two fire buttons in bits 6 and 7, the OVL
        // and LED lines in bits 0 and 1, and the drive status in between.
        if (is_a) {
            step_pot_inputs(false); // original handle_joystick_buttons
            // Button pins are inputs, not mutations of the PRA output latch.
            // On the original A500 CIA, output-low also pulls each pin low.
            u8 pins = 0xc0;
            if (joy_fire_[0]) pins &= ~0x40;
            if (joy_fire_[1]) pins &= ~0x80;
            pins &= static_cast<u8>(cia.pra | ~cia.ddra);
            return static_cast<u8>((pins & 0xc0) | ((cia.pra | (cia.ddra ^ 3)) & 3) | disk_status_bits());
        }
        return cia.pra;
    case CIA_PRB: return cia.prb;
    case CIA_DDRA: return cia.ddra;
    case CIA_DDRB: return cia.ddrb;
    case CIA_TALO: return static_cast<u8>(cia.timer_a);
    case CIA_TAHI: return static_cast<u8>(cia.timer_a >> 8);
    case CIA_TBLO: return static_cast<u8>(cia.timer_b);
    case CIA_TBHI: return static_cast<u8>(cia.timer_b >> 8);
    case CIA_TODLOW: {
        const u8 value = static_cast<u8>(cia.tod_latched ? cia.tod_latch : cia.tod);
        cia.tod_latched = false;
        return value;
    }
    case CIA_TODMID:
        return static_cast<u8>((cia.tod_latched ? cia.tod_latch : cia.tod) >> 8);
    case CIA_TODHI:
        // Original CIA_read case10: repeat high reads do not refresh a latch.
        if (!cia.tod_latched) {
            cia.tod_latch = cia.tod;
            if (!(cia.crb & 0x80)) cia.tod_latched = true;
        }
        return static_cast<u8>(cia.tod_latch >> 16);
    case CIA_SDR:
        // Original CIA_read case12 has no acknowledge/read side effect.
        // CIA-B serial pin reception remains outside the native model.
        return is_a ? cia_a_sdr_ : 0;
    case CIA_ICR: {
        // Reading the interrupt control register returns the pending sources
        // and clears them, which is how the handler acknowledges.
        const u8 data = cia.icr_data;
        const u8 value = static_cast<u8>(data | (cia.irq ? ICR_IR : 0));
        cia.icr_data = 0;
        cia.irq = false;
        return value;
    }
    case CIA_CRA: return cia.cra;
    case CIA_CRB: return cia.crb;
    default: return 0xff;
    }
}

void Chipset::cia_write(Cia& cia, u32 index, u8 value, bool is_a) {
    const auto write_timer_high = [&](u16& latch, u16& timer, u8& control,
                                      CiaTimerPipeline& pipeline) {
        latch = static_cast<u16>((latch & 0x00ff) | (value << 8));
        const bool stopped = !(control & CR_START);
        const bool one_shot = (control & CR_RUNMODE) != 0;
        if (config_.cia_eclock_pipeline) {
            if (stopped) pipeline.deferred |= LoadTimer << 1 | LoadTimer << 2;
            if (one_shot)
                pipeline.deferred |= LoadTimer << 2 |
                                     HoldOneShot << 1 | ReloadZeroWithoutInterrupt << 1;
        } else if (stopped || one_shot) {
            timer = latch;
        }
        if (one_shot) control |= CR_START;
    };
    const auto write_timer_control = [&](u8& control, u16& timer, u16 latch,
                                         CiaTimerPipeline& pipeline, u8 mask) {
        if (config_.cia_eclock_pipeline) {
            if (value & CR_LOAD) {
                pipeline.deferred |= LoadTimer << 2 | DelayStopAtZero |
                                     DelayStopAtZero << 1 | ReloadZeroWithoutInterrupt << 1;
                if (!(control & CR_START)) pipeline.deferred |= LoadTimer << 1;
            }
            if (!(value & CR_START)) pipeline.input &= 2;
        } else if (value & CR_LOAD) {
            timer = latch;
        }
        control = static_cast<u8>(value & mask);
    };
    switch (index) {
    case CIA_PRA:
        cia.pra = value;
        if (is_a) step_pot_inputs(false); // original ordinary handle_cd32_joystick_cia
        break;
    case CIA_PRB:
        cia.prb = value;
        // CIA-B port B is the drive control register: motor, select, side,
        // direction and step.
        if (!is_a) disk_write_ciab_prb(value);
        break;
    case CIA_DDRA: cia.ddra = value; break;
    case CIA_DDRB: cia.ddrb = value; break;
    case CIA_TALO: cia.latch_a = static_cast<u16>((cia.latch_a & 0xff00) | value); break;
    case CIA_TAHI:
        write_timer_high(cia.latch_a, cia.timer_a, cia.cra, cia.pipeline_a);
        break;
    case CIA_TBLO: cia.latch_b = static_cast<u16>((cia.latch_b & 0xff00) | value); break;
    case CIA_TBHI:
        write_timer_high(cia.latch_b, cia.timer_b, cia.crb, cia.pipeline_b);
        break;
    case CIA_SDR:
        // A CPU write replaces the data byte. CRA still owns the keyboard handshake.
        if (is_a) cia_a_sdr_ = value;
        break;
    case CIA_ICR:
        if (value & ICR_SET) cia.icr_mask = static_cast<u8>(cia.icr_mask | (value & 0x1f));
        else cia.icr_mask = static_cast<u8>(cia.icr_mask & ~(value & 0x1f));
        // Original cia.c CIA_write case 13 calls RethinkICR: enabling a
        // pending source asserts IRQ without waiting for another event.
        cia_rethink_interrupt(cia, is_a);
        break;
    case CIA_CRA: {
        // Original WriteCIAA case14 ends the keyboard handshake on the
        // serial-output bit's 1->0 transition, independent of SDR reads.
        const bool acknowledge = is_a && (cia.cra & 0x40) && !(value & 0x40);
        // CIA_cr_write clears the write-only LOAD strobe and unused CRA bit7.
        write_timer_control(cia.cra, cia.timer_a, cia.latch_a, cia.pipeline_a, 0x6f);
        if (acknowledge) {
            key_in_flight_ = false;
            deliver_next_key();
        }
        break;
    }
    case CIA_CRB:
        write_timer_control(cia.crb, cia.timer_b, cia.latch_b, cia.pipeline_b, 0xef);
        break;
    case CIA_TODLOW:
    case CIA_TODMID:
    case CIA_TODHI: {
        const unsigned shift = (index - CIA_TODLOW) * 8;
        u32& destination = (cia.crb & 0x80) ? cia.tod_alarm : cia.tod;
        destination = (destination & ~(0xffu << shift)) | (static_cast<u32>(value) << shift);
        if (!(cia.crb & 0x80)) {
            if (index == CIA_TODHI) cia.tod_running = false;
            if (index == CIA_TODLOW) {
                cia.tod_running = true;
                if (cia.tod == cia.tod_alarm) {
                    cia.icr_data = static_cast<u8>(cia.icr_data | ICR_ALRM);
                    cia_rethink_interrupt(cia, is_a);
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

void Chipset::cia_rethink_interrupt(Cia& cia, bool is_a) {
    // RethinkICR latches the source before signalling Paula. Reading ICR
    // acknowledges the source, while a mask write can leave it latched.
    if ((cia.icr_data & cia.icr_mask & 0x1f) && !cia.irq) {
        cia.irq = true;
        request_cia_interrupt(is_a ? INTF_PORTS : INTF_EXTER);
    }
}

void Chipset::cia_tod_pulse(Cia& cia, bool is_a) {
    if (!cia.tod_running) return;
    cia.tod = (cia.tod + 1) & 0xffffff;
    if (cia.tod == cia.tod_alarm) {
        cia.icr_data = static_cast<u8>(cia.icr_data | ICR_ALRM);
        cia_rethink_interrupt(cia, is_a);
    }
}

void Chipset::cia_step() {
    if (config_.cia_eclock_pipeline) {
        // Steady timers can account for this edge without visiting the timer pipeline.
        if (cia_can_defer_eclocks(1)) {
            cia_account_eclocks(1);
        } else {
            cia_step_eclock(cia_a_, true);
            cia_step_eclock(cia_b_, false);
        }
        return;
    }

    auto tick = [&](Cia& cia, bool is_a) {
        bool fired = false;
        bool underflow_a = false;

        // A in CNT-input mode does not consume internal E-clock pulses.
        if ((cia.cra & (CR_START | CR_CNT)) == CR_START) {
            if (cia.timer_a == 0) {
                cia.timer_a = cia.latch_a;
                cia.icr_data = static_cast<u8>(cia.icr_data | ICR_TA);
                fired = true;
                underflow_a = true;
                // A one-shot timer stops itself after underflowing.
                if (cia.cra & CR_RUNMODE) cia.cra = static_cast<u8>(cia.cra & ~CR_START);
            } else {
                --cia.timer_a;
            }
        }

        // Original CIA_update_check: B INMODE=00 consumes E-clock pulses;
        // INMODE=10 consumes A underflows. CNT edges and CNT-gated mode11
        // require an external pin model, which this runtime does not yet have.
        const u8 mode_b = static_cast<u8>(cia.crb & (CR_CNT | CR_COUNT_A));
        const bool pulse_b = mode_b == 0 || (mode_b == CR_COUNT_A && underflow_a);
        if ((cia.crb & CR_START) && pulse_b) {
            if (cia.timer_b == 0) {
                cia.timer_b = cia.latch_b;
                cia.icr_data = static_cast<u8>(cia.icr_data | ICR_TB);
                fired = true;
                if (cia.crb & CR_RUNMODE) cia.crb = static_cast<u8>(cia.crb & ~CR_START);
            } else {
                --cia.timer_b;
            }
        }

        if (fired) cia_rethink_interrupt(cia, is_a);
    };

    tick(cia_a_, true);
    tick(cia_b_, false);
}

bool Chipset::cia_can_defer_eclocks(u32 ticks) const {
    if (!config_.cia_eclock_pipeline) return false;
    const auto steady = [ticks](u16 counter, const CiaTimerPipeline& pipe, u8 control, u8 clock_mask) {
        if (pipe.deferred) return false;
        const bool running = (control & (clock_mask | CR_START)) == CR_START;
        return running ? pipe.input == 3 && counter > ticks : pipe.input == 0;
    };
    const auto can_defer = [&](const Cia& cia) {
        // With no timer A underflow, a chained timer B gains no new input.
        return !cia.pending_timer_sources &&
               (cia.irq || !(cia.icr_data & cia.icr_mask & 0x1f)) &&
               steady(cia.timer_a, cia.pipeline_a, cia.cra, CR_CNT) &&
               steady(cia.timer_b, cia.pipeline_b, cia.crb, CR_CNT | CR_COUNT_A);
    };
    return can_defer(cia_a_) && can_defer(cia_b_);
}

void Chipset::cia_account_eclocks(u32 ticks) {
    for (auto* cia : {&cia_a_, &cia_b_}) {
        if (cia->pipeline_a.input) cia->timer_a = static_cast<u16>(cia->timer_a - ticks);
        if (cia->pipeline_b.input) cia->timer_b = static_cast<u16>(cia->timer_b - ticks);
    }
}

void Chipset::cia_step_eclock(Cia& cia, bool is_a) {
    // Timer underflows become visible to ICR one E-clock after detection.
    cia.icr_data |= cia.pending_timer_sources;
    cia.pending_timer_sources = 0;

    enum class TimerEvent { None, Reload, Interrupt };
    const auto tick = [](u16& counter, u16 latch, u8& control, CiaTimerPipeline& pipe,
                          u8 clock_mode_mask, bool chained_pulse) {
        const u32 due = pipe.deferred;
        if (!due && !chained_pulse) {
            const bool eclock_running = (control & (clock_mode_mask | CR_START)) == CR_START;
            if (pipe.input == 0 && !eclock_running) return TimerEvent::None;
            // Both input stages remain populated during steady E-clock
            // counting. Underflow and the zero-latch case use the full path.
            if (pipe.input == 3 && eclock_running && counter > 1) {
                --counter;
                return TimerEvent::None;
            }
        }
        pipe.deferred = (due >> 1) & kCiaTimerDelayMask;
        if (due & LoadTimer) {
            counter = latch;
            pipe.input &= 2;
        }
        TimerEvent event = TimerEvent::None;
        if (due & StopAndInterrupt) {
            control &= ~CR_START;
            event = TimerEvent::Interrupt;
        }
        const bool hold_start = (due & DelayStopAtZero) && counter == 0;
        const bool external_clock = (control & clock_mode_mask) != 0;
        const bool timer_b_external = (clock_mode_mask & CR_COUNT_A) && external_clock;
        const bool count = (pipe.input & 1) != 0;
        pipe.input >>= 1;
        if (!external_clock && (control & CR_START)) pipe.input |= 2;
        if (!counter && !latch && (pipe.input & 1))
            event = due & ReloadZeroWithoutInterrupt ? TimerEvent::Reload : TimerEvent::Interrupt;
        if (count) {
            if (timer_b_external && counter == 0) {
                event = TimerEvent::Interrupt;
            } else {
                --counter;
                if (!timer_b_external && counter == 0) event = TimerEvent::Interrupt;
            }
        }
        if (chained_pulse) pipe.input |= 2;
        if (event != TimerEvent::None) {
            counter = latch;
            if (!(due & HoldOneShot)) {
                if (control & CR_RUNMODE) {
                    if (hold_start) pipe.deferred |= StopAndInterrupt;
                    else control &= ~CR_START;
                    pipe.input = 0;
                } else {
                    pipe.input &= 2;
                }
            }
        }
        return event;
    };
    const auto a = tick(cia.timer_a, cia.latch_a, cia.cra, cia.pipeline_a, CR_CNT, false);
    const bool pulse_b = a != TimerEvent::None &&
                         (cia.crb & (CR_CNT | CR_COUNT_A | CR_START)) == (CR_COUNT_A | CR_START);
    const auto b = tick(cia.timer_b, cia.latch_b, cia.crb, cia.pipeline_b, CR_CNT | CR_COUNT_A, pulse_b);
    if (a == TimerEvent::Interrupt) cia.pending_timer_sources |= ICR_TA;
    if (b == TimerEvent::Interrupt) cia.pending_timer_sources |= ICR_TB;
    cia_rethink_interrupt(cia, is_a);
}

} // namespace arecomp
