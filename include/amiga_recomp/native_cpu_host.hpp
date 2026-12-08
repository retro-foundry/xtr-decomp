// Host a one-instruction CPU library on native memory and hardware.
#pragma once
#include <algorithm>
#include <exception>
#include <functional>
#include <limits>
#include <stdexcept>
#include "amiga_recomp/fragment_68020.hpp"
#include "amiga_recomp/original_devices.h"

namespace arecomp {

struct TranslatedCpuApi {
    int (*initialize)(u32, arecomp_original_read, arecomp_original_write);
    arecomp_original_execute execute;
    u32 (*interpreter_enabled)();
};

class NativeCpuHost {
public:
    NativeCpuHost(Runtime& runtime, TranslatedCpuApi api, u32 abi = ARECOMP_ORIGINAL_DEVICES_ABI)
        : runtime_(runtime), api_(api), timed_(abi == ARECOMP_ORIGINAL_DEVICES_ABI) {
        if (!timed_ && abi != ARECOMP_ORIGINAL_68020_ABI)
            throw std::runtime_error("Unsupported native CPU ABI");
        if (!runtime.memory().strict_unmapped())
            throw std::runtime_error("Native CPU host requires strict unmapped memory");
        if (!api.initialize || !api.execute || !api.interpreter_enabled || api.interpreter_enabled())
            throw std::runtime_error("Native host requires an interpreter-disabled CPU library");
        Scope scope(*this);
        const auto result = api_.initialize(abi, read, write);
        check_callbacks();
        if (result != 1) throw std::runtime_error("Translated CPU initialization refused");
    }
    NativeCpuHost(const NativeCpuHost&) = delete;
    NativeCpuHost& operator=(const NativeCpuHost&) = delete;

    // False means no guest instruction was executed: STOP wait or interrupt entry.
    // Failure is terminal. Data/MMIO accesses already issued are not rolled back.
    using InstructionEntry = std::function<void(const M68kState&)>;
    // Called only for the instruction actually dispatched, after IRQ/STOP handling.
    // External input owners may supply guest memory through their explicit adapters.
    bool step(M68kState& cpu, const InstructionEntry& instruction_entry = {}) {
        if (failed_ || cpu.halted) throw std::runtime_error("Native CPU session is halted");
        try {
            if (timed_) {
                runtime_.advance_cpu_cycles(cpu, 0);
                if (runtime_.interrupt_should_preempt(cpu)) {
                    cpu.pc = runtime_.enter_pending_interrupt(cpu, cpu.pc);
                    return false;
                }
            } else {
                // The Runtime's sampled interrupt level is updated by its clock.
                if (const auto* hardware = runtime_.hardware()) {
                    const auto level = hardware->pending_interrupt_level();
                    if (level == 7 || level > cpu.int_mask)
                        throw std::runtime_error("Untimed 68020 host cannot deliver an interrupt");
                }
            }
            if (cpu.stopped) {
                if (!timed_) throw std::runtime_error("Untimed 68020 host cannot advance STOP");
                if (!runtime_.hardware()) throw std::runtime_error("STOP requires a native hardware clock");
                runtime_.advance_cpu_cycles(cpu, 4);
                if (runtime_.interrupt_should_preempt(cpu))
                    cpu.pc = runtime_.enter_pending_interrupt(cpu, cpu.pc);
                return false;
            }
            if (instruction_entry) instruction_entry(cpu);
            arecomp_original_cpu wire{};
            std::copy_n(cpu.d, 8, wire.regs);
            std::copy_n(cpu.a, 8, wire.regs + 8);
            wire.pc = cpu.pc; wire.sr = cpu.sr(); wire.usp = cpu.usp; wire.ssp = cpu.ssp;
            Scope scope(*this);
            const int result = api_.execute(&wire);
            check_callbacks();
            const bool valid_cycles = timed_ ? wire.cycles >= 1 && wire.cycles <= 4096 : wire.cycles == 0;
            if (result != 1 || !valid_cycles ||
                wire.length < 2 || wire.length > 10 || (wire.length & 1) || wire.stopped > 1 ||
                (wire.sr & ~static_cast<u32>(SR_IMPLEMENTED_68000)) ||
                cpu.cycles > std::numeric_limits<u64>::max() - wire.cycles)
                throw std::runtime_error("Translated instruction refused or returned an invalid ABI record");
            // set_sr may swap A7. Replace all registers afterward with their wire owners.
            cpu.set_sr(static_cast<u16>(wire.sr));
            std::copy_n(wire.regs, 8, cpu.d);
            std::copy_n(wire.regs + 8, 8, cpu.a);
            cpu.usp = wire.usp; cpu.ssp = wire.ssp; cpu.pc = wire.pc;
            cpu.stopped = wire.stopped != 0;
            if (timed_) runtime_.advance_cpu_cycles(cpu, wire.cycles);
            return true;
        } catch (...) {
            failed_ = true;
            cpu.halted = true;
            throw;
        }
    }

private:
    Runtime& runtime_;
    TranslatedCpuApi api_;
    bool timed_;
    std::exception_ptr callback_error_;
    bool failed_ = false;
    inline static thread_local NativeCpuHost* active_ = nullptr;
    struct Scope {
        explicit Scope(NativeCpuHost& host) {
            if (active_) throw std::runtime_error("Nested translated CPU calls are unsupported");
            active_ = &host;
        }
        ~Scope() { active_ = nullptr; }
    };
    void check_callbacks() {
        if (callback_error_) std::rethrow_exception(callback_error_);
    }
    static u32 read(u32 address, u32 bits) noexcept {
        if (!active_ || active_->callback_error_) return 0;
        try {
            auto& runtime = active_->runtime_;
            auto& memory = runtime.memory();
            switch (bits) {
            case ARECOMP_ORIGINAL_INSPECT_BYTE: {
                u8 value = 0;
                if (!memory.inspect_instruction_byte(address, value))
                    throw std::runtime_error("Instruction inspection requires explicitly owned executable bytes");
                return value;
            }
            case 8: return memory.read8(address);
            case 16: return active_->timed_ ? memory.read16(address) : read_ram16_68020(runtime, address);
            case 32: return active_->timed_ ? memory.read32(address) : read_ram32_68020(runtime, address);
            default: throw std::runtime_error("Unsupported translated CPU read width");
            }
        } catch (...) { active_->callback_error_ = std::current_exception(); return 0; }
    }
    static void write(u32 address, u32 value, u32 bits) noexcept {
        if (!active_ || active_->callback_error_) return;
        try {
            auto& runtime = active_->runtime_;
            auto& memory = runtime.memory();
            switch (bits) {
            case 8: memory.write8(address, static_cast<u8>(value)); break;
            case 16:
                if (active_->timed_) memory.write16(address, static_cast<u16>(value));
                else write_ram16_68020(runtime, address, static_cast<u16>(value));
                break;
            case 32:
                if (active_->timed_) memory.write32(address, value);
                else write_ram32_68020(runtime, address, value);
                break;
            default: throw std::runtime_error("Unsupported translated CPU write width");
            }
        } catch (...) { active_->callback_error_ = std::current_exception(); }
    }
};
} // namespace arecomp
