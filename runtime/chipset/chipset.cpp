// Chipset core: register decode, DMA control, interrupts and the beam.
#include "amiga_recomp/chipset.hpp"
#include <cassert>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace arecomp {

bool Chipset::import_original_ocs_register_bank(const std::vector<u8>& raw,
                                              std::optional<u16> masked_cpu_sr) {
    if (now_ || frames_ || pending_level_ || config_.aga_palette || config_.aga_bitplane_fetch ||
        raw.size() != 360 ||
        raw[0] || raw[1] || raw[2] || raw[3]) return false;
    auto imported = regs_;
    unsigned at = 4;
    for (unsigned offset = 0; offset < 0x200; offset += 2) {
        if ((offset >= 0xa0 && offset < 0xe0) || (offset >= 0x120 && offset < 0x180)) continue;
        imported[offset >> 1] = static_cast<u16>(raw[at] << 8 | raw[at+1]);
        at += 2;
    }
    const auto word = [&](u32 offset) { return imported[offset >> 1]; };
    if (word(0x002) != word(reg::DMACON) || word(0x01c) != word(reg::INTENA) ||
        word(0x01e) != word(reg::INTREQ) || word(0x010) != word(reg::ADKCON) ||
        word(reg::DMACON) & ~DMAF_WRITABLE ||
        (word(reg::INTENA) | word(reg::INTREQ) | word(reg::ADKCON)) & 0x8000) return false;
    if (masked_cpu_sr && (*masked_cpu_sr & (~SR_IMPLEMENTED_68000 | SR_T1))) return false;
    u8 level = 0;
    if (word(reg::INTENA) & INTF_INTEN) {
        const u16 active = static_cast<u16>(word(reg::INTENA) & word(reg::INTREQ) & 0x3fff);
        for (unsigned bit = 0; bit < 14; ++bit)
            if (active & (1u << bit)) level = std::max(level, interrupt_level_for_bit(bit));
    }
    // Only a masked, already-latched level can be represented without deciding
    // an immediate original CPU interrupt-delivery phase. Default stays strict.
    if (level && (!masked_cpu_sr || level > ((*masked_cpu_sr >> 8) & 7))) return false;
    for (unsigned offset = reg::COLOR00; offset < reg::COLOR00 + 64; offset += 2)
        if (word(offset) & 0xf000) return false;
    regs_ = imported;
    pending_level_ = level;
    audio_next_event_ = now_;
    return true;
}

bool Chipset::import_clock_origin(const ChipsetClockOrigin& origin) {
    const u64 field_ticks = static_cast<u64>(lines_per_frame_) *
                            colour_clocks_per_line_ * kCpuCyclesPerColourClock;
    if (now_ || frames_ || hpos_ || vpos_ || (!origin.long_frame && !config_.interlaced_fields) ||
        origin.cpu_ticks % kCpuCyclesPerColourClock ||
        origin.cpu_ticks > std::numeric_limits<MasterTick>::max() - field_ticks ||
        origin.vpos >= lines_per_frame_ || origin.hpos >= colour_clocks_per_line_ ||
        origin.cia_colour_clock_phase >= kCiaTicksPerColourClock) return false;
    now_ = origin.cpu_ticks;
    audio_span_begin_ = now_;
    audio_counters_until_ = audio_next_event_ = now_;
    vpos_ = origin.vpos;
    hpos_ = origin.hpos;
    schedule_bitplane_fetch(hpos_);
    schedule_copper_wait();
    cia_divider_ = origin.cia_colour_clock_phase;
    long_field_ = origin.long_frame;
    return true;
}

namespace {

// Chip RAM is what DMA can see. Agnus drives 21 address bits on an A500 with
// 1 MiB of Chip RAM; pointers are always even.
constexpr u32 kDmaAddressMask = 0x001ffffe;

u32 combine_pointer(u16 high, u16 low) {
    return ((static_cast<u32>(high) << 16) | low) & kDmaAddressMask;
}

} // namespace

const char* custom_register_name(u32 offset) noexcept {
    switch (offset & 0x1fe) {
    case reg::DMACONR: return "DMACONR";
    case reg::VPOSR: return "VPOSR";
    case reg::VHPOSR: return "VHPOSR";
    case reg::JOY0DAT: return "JOY0DAT";
    case reg::JOY1DAT: return "JOY1DAT";
    case reg::CLXDAT: return "CLXDAT";
    case reg::ADKCONR: return "ADKCONR";
    case reg::POTGOR: return "POTGOR";
    case reg::INTENAR: return "INTENAR";
    case reg::INTREQR: return "INTREQR";
    case reg::DSKPTH: return "DSKPTH";
    case reg::DSKLEN: return "DSKLEN";
    case reg::VPOSW: return "VPOSW";
    case reg::VHPOSW: return "VHPOSW";
    case reg::COPCON: return "COPCON";
    case reg::POTGO: return "POTGO";
    case reg::BLTCON0: return "BLTCON0";
    case reg::BLTCON1: return "BLTCON1";
    case reg::BLTAFWM: return "BLTAFWM";
    case reg::BLTALWM: return "BLTALWM";
    case reg::BLTCPTH: return "BLTCPTH";
    case reg::BLTBPTH: return "BLTBPTH";
    case reg::BLTAPTH: return "BLTAPTH";
    case reg::BLTDPTH: return "BLTDPTH";
    case reg::BLTSIZE: return "BLTSIZE";
    case reg::BLTCMOD: return "BLTCMOD";
    case reg::BLTBMOD: return "BLTBMOD";
    case reg::BLTAMOD: return "BLTAMOD";
    case reg::BLTDMOD: return "BLTDMOD";
    case reg::BLTCDAT: return "BLTCDAT";
    case reg::BLTBDAT: return "BLTBDAT";
    case reg::BLTADAT: return "BLTADAT";
    case reg::COP1LCH: return "COP1LCH";
    case reg::COP1LCL: return "COP1LCL";
    case reg::COP2LCH: return "COP2LCH";
    case reg::COP2LCL: return "COP2LCL";
    case reg::COPJMP1: return "COPJMP1";
    case reg::COPJMP2: return "COPJMP2";
    case reg::DIWSTRT: return "DIWSTRT";
    case reg::DIWSTOP: return "DIWSTOP";
    case reg::DDFSTRT: return "DDFSTRT";
    case reg::DDFSTOP: return "DDFSTOP";
    case reg::DMACON: return "DMACON";
    case reg::INTENA: return "INTENA";
    case reg::INTREQ: return "INTREQ";
    case reg::ADKCON: return "ADKCON";
    case reg::BPLCON0: return "BPLCON0";
    case reg::BPLCON1: return "BPLCON1";
    case reg::FMODE: return "FMODE";
    case reg::BPLCON2: return "BPLCON2";
    case reg::BPL1MOD: return "BPL1MOD";
    case reg::BPL2MOD: return "BPL2MOD";
    default: break;
    }
    if (offset >= reg::COLOR00 && offset < reg::COLOR00 + 64) return "COLORxx";
    if (offset >= reg::BPL1PTH && offset < reg::BPL1PTH + 24) return "BPLxPT";
    if (offset >= reg::SPR0PTH && offset < reg::SPR0PTH + 32) return "SPRxPT";
    if (offset >= reg::SPR0POS && offset < reg::SPR0POS + 64) return "SPRxCTL";
    if (offset >= reg::AUD0LCH && offset < reg::AUD0LCH + 64) return "AUDxxx";
    if (offset >= reg::BPL1DAT && offset < reg::BPL1DAT + 12) return "BPLxDAT";
    return nullptr;
}

Chipset::Chipset(GuestMemory& memory, Runtime& runtime, ChipsetConfig config)
    : memory_(memory), runtime_(runtime), config_(config) {
    lines_per_frame_ = config_.standard == VideoStandard::Pal ? kLinesPerFramePal
                                                              : kLinesPerFrameNtsc;
    colour_clocks_per_line_ = config_.standard == VideoStandard::Pal
                                  ? kColourClocksPerLinePal
                                  : kColourClocksPerLineNtsc;

    // Power-on values that matter: no DMA, no interrupts, sane display window.
    regs_[reg::DIWSTRT >> 1] = 0x2c81;
    regs_[reg::DIWSTOP >> 1] = 0xf4c1;
    regs_[reg::DDFSTRT >> 1] = 0x0038;
    regs_[reg::DDFSTOP >> 1] = 0x00d0;
    if (config_.aga_palette) regs_[reg::BPLCON4 >> 1] = 0x0011;
    for (auto& channel : audio_) channel.length = 1;

    recompute_display_window();
    begin_frame();
}

void Chipset::map(GuestMemory& memory) {
    memory.map_device(kCustomBase, kCustomSize, this, RegionKind::Custom, "custom");
    memory.map_device(kCiaBase, kCiaSize, this, RegionKind::Cia, "cia");
}

// ---------------------------------------------------------------------------
// Bus interface
// ---------------------------------------------------------------------------

u16 Chipset::read16(u32 addr) {
    if (addr >= kCiaBase && addr < kCiaBase + kCiaSize) {
        // A word access to CIA space reads two different bytes; games use byte
        // accesses, but be consistent rather than inventing a word register.
        const u16 high = read8(addr);
        const u16 low = read8(addr + 1);
        return static_cast<u16>((high << 8) | low);
    }
    return read_register(addr & 0x1fe);
}

u8 Chipset::read8(u32 addr) {
    if (addr >= kCiaBase && addr < kCiaBase + kCiaSize) {
        // CIA-A is selected by A12 low, CIA-B by A13 low; the register index
        // is in A8-A12 (AMIGA.md, CIA addressing).
        const u32 index = (addr >> 8) & 0x0f;
        if ((addr & 0x1000) == 0) return cia_read(cia_a_, index, true);
        if ((addr & 0x2000) == 0) return cia_read(cia_b_, index, false);
        return 0xff;
    }
    const u16 word = read_register(addr & 0x1fe);
    return (addr & 1) ? static_cast<u8>(word) : static_cast<u8>(word >> 8);
}

void Chipset::write16(u32 addr, u16 value) {
    if (addr >= kCiaBase && addr < kCiaBase + kCiaSize) {
        write8(addr, static_cast<u8>(value >> 8));
        write8(addr + 1, static_cast<u8>(value));
        return;
    }
    write_register(addr & 0x1fe, value, false);
}

void Chipset::write8(u32 addr, u8 value) {
    if (addr >= kCiaBase && addr < kCiaBase + kCiaSize) {
        const u32 index = (addr >> 8) & 0x0f;
        if ((addr & 0x1000) == 0) cia_write(cia_a_, index, value, true);
        else if ((addr & 0x2000) == 0) cia_write(cia_b_, index, value, false);
        return;
    }
    // A byte write to a custom register writes the whole word on real
    // hardware, with the byte duplicated into both halves.
    write_register(addr & 0x1fe, static_cast<u16>((value << 8) | value), false);
}

// ---------------------------------------------------------------------------
// Register file
// ---------------------------------------------------------------------------

void Chipset::strobe_copper(u32 offset) {
    const auto location = (offset == reg::COPJMP1 ? reg::COP1LCH : reg::COP2LCH) >> 1;
    copper_reset(combine_pointer(regs_[location], regs_[location + 1]));
}

u16 Chipset::read_register(u32 offset) {
    if (config_.aga_palette && offset >= reg::COLOR00 && offset < reg::COLOR00 + 64)
        return read_aga_colour((offset - reg::COLOR00) / 2);
    switch (offset) {
    case reg::COPJMP1:
    case reg::COPJMP2:
        // Copper start strobes on an access, including a CPU read. Retain
        // the register-view read value until chip-bus readback is modeled.
        strobe_copper(offset);
        return regs_[offset >> 1];
    case reg::DMACONR:
        return static_cast<u16>(regs_[reg::DMACON >> 1] |
                                (blitter_.active ? DMAF_BLTDONE : 0) |
                                (blitter_.any_nonzero ? 0 : DMAF_BLTNZERO));
    case reg::VPOSR: {
        // Original vhpos_adj: at internal HP=0 the visible vertical counter
        // still belongs to the previous fixed-geometry line.
        const u32 visible_vpos = hpos_ == 0 && (now_ || vpos_) ?
            (vpos_ + lines_per_frame_ - 1) % lines_per_frame_ : vpos_;
        // Bit 15 is the long-frame flag; bit 0 is vpos bit 8.
        return static_cast<u16>(((visible_vpos >> 8) & 1) | (long_field_ ? 0x8000 : 0));
    }
    case reg::VHPOSR: {
        const u32 visible_hpos = (hpos_ + 1) % colour_clocks_per_line_;
        const u32 visible_vpos = hpos_ == 0 && (now_ || vpos_) ?
            (vpos_ + lines_per_frame_ - 1) % lines_per_frame_ : vpos_;
        return static_cast<u16>(((visible_vpos & 0xff) << 8) | visible_hpos);
    }
    case reg::JOY0DAT: return joy_dat_[0];
    case reg::JOY1DAT: return joy_dat_[1];
    case reg::ADKCONR: return regs_[reg::ADKCON >> 1];
    case reg::INTENAR: return regs_[reg::INTENA >> 1];
    case reg::INTREQR: return regs_[reg::INTREQ >> 1];
    case reg::CLXDAT: {
        const u16 value = regs_[reg::CLXDAT >> 1];
        regs_[reg::CLXDAT >> 1] = 0;   // cleared by reading
        return value;
    }
    case reg::POT0DAT: case reg::POT1DAT: {
        const auto& port = pot_input_.ports[offset == reg::POT0DAT ? 0 : 1];
        return static_cast<u16>(port.axes[1].counter << 8 | port.axes[0].counter);
    }
    case reg::POTGOR: {
        step_pot_inputs(false);
        u16 value = 0;
        for (unsigned port = 0; port < 2; ++port)
            for (unsigned axis = 0; axis < 2; ++axis)
                if (pot_input_.ports[port].axes[axis].capacitor > 100)
                    value |= static_cast<u16>(0x100u << (port * 4 + axis * 2));
        return value;
    }
    case reg::SERDATR: return 0x2000;  // transmit buffer empty
    case reg::DSKBYTR: return 0;
    default:
        return regs_[offset >> 1];
    }
}

void Chipset::write_register(u32 offset, u16 value, bool from_copper) {
    if (before_register_write_) before_register_write_(offset, value, from_copper);
    if (config_.log_register_writes) {
        log_.push_back({now_, offset, value, static_cast<u16>(vpos_),
                        static_cast<u16>(hpos_), from_copper});
    }
    if (config_.aga_palette && offset >= reg::COLOR00 && offset < reg::COLOR00 + 64) {
        write_aga_colour((offset - reg::COLOR00) / 2, value);
        return;
    }
    if (offset >= reg::COLOR00 && offset < reg::COLOR00 + 64 &&
        ((regs_[offset >> 1] ^ value) & 0x0fff)) sprite_palette_dirty_ = true;
    if (config_.aga_palette && offset == reg::BPLCON4 &&
        ((regs_[offset >> 1] ^ value) & 0x00ff)) sprite_row_dirty_ = true;
    if (config_.aga_palette && offset == reg::BPLCON3 &&
        ((regs_[offset >> 1] ^ value) & 0x00c0)) sprite_row_dirty_ = true;

    // The four set/clear registers. Never modelled as plain assignment
    // (AMIGA_RECOMP.md 18).
    auto set_clear = [&](u32 target, u16 writable_mask) {
        u16& r = regs_[target >> 1];
        const u16 bits = value & writable_mask;
        if (value & 0x8000) r = static_cast<u16>(r | bits);
        else r = static_cast<u16>(r & ~bits);
    };

    // A targeted trace of the registers that decide whether interrupts and DMA
    // happen at all. These are the first things to check when a game sits in a
    // wait loop (AMIGA_RECOMP.md 33).
    static const bool trace_control = std::getenv("ARECOMP_REG_TRACE") != nullptr;
    if (trace_control && (offset == reg::INTENA || offset == reg::INTREQ ||
                          offset == reg::DMACON || offset == reg::COP1LCH ||
                          offset == reg::COP1LCL || offset == reg::COPJMP1 ||
                          offset == reg::BPLCON0)) {
        std::fprintf(stderr, "[reg] %s <- $%04x  (vpos %u, %s)\n",
                     custom_register_name(offset), value, vpos_,
                     from_copper ? "copper" : "cpu");
    }

    switch (offset) {
    case reg::DMACON: {
        const u16 previous_audio = audio_dma_channels(regs_[reg::DMACON >> 1]);
        set_clear(reg::DMACON, DMAF_WRITABLE);
        const u16 control = regs_[reg::DMACON >> 1];
        copper_.enabled = (control & (DMAF_MASTER | DMAF_COPPER)) == (DMAF_MASTER | DMAF_COPPER);
        if (audio_dma_channels(control) != previous_audio) audio_next_event_ = now_;
        return;
    }

    case reg::INTENA:
        set_clear(reg::INTENA, 0x7fff);
        update_interrupts();
        return;

    case reg::INTREQ: {
        const u16 previous = regs_[reg::INTREQ >> 1];
        set_clear(reg::INTREQ, 0x7fff);
        update_interrupts();
        // A CIA whose ICR is still latched can reassert after the CPU
        // acknowledges Paula. The original rethinks on each changed INTREQ.
        if (config_.cia_paula_irq_delay && regs_[reg::INTREQ >> 1] != previous) {
            if (cia_a_.irq) request_cia_interrupt(INTF_PORTS);
            if (cia_b_.irq) request_cia_interrupt(INTF_EXTER);
        }
        return;
    }

    case reg::ADKCON:
        set_clear(reg::ADKCON, 0x7fff);
        return;

    case reg::COPJMP1:
    case reg::COPJMP2:
        strobe_copper(offset);
        return;

    case reg::BLTSIZE:
        regs_[offset >> 1] = value;
        blitter_start();
        return;

    case reg::DSKLEN:
        regs_[offset >> 1] = value;
        disk_start_dma();
        return;

    case reg::POTGO: write_potgo(value); return;
    case reg::JOYTEST:
        regs_[offset >> 1] = value;
        // Original JOYTEST replaces bits 2..7 of both axes on both ports.
        for (auto& counter : joy_dat_)
            counter = static_cast<u16>((counter & 0x0303) | (value & 0xfcfc));
        mouse_x_ = static_cast<u8>(joy_dat_[0]);
        mouse_y_ = static_cast<u8>(joy_dat_[0] >> 8);
        return;

    case reg::DIWSTRT:
    case reg::DIWSTOP:
    case reg::DDFSTRT:
    case reg::DDFSTOP:
    case reg::BPLCON0:
    case reg::BPLCON1:
        regs_[offset >> 1] = value;
        recompute_display_window();
        return;

    case reg::FMODE:
        regs_[offset >> 1] = config_.aga_bitplane_fetch ? value & 0xc00f : value;
        if (config_.aga_bitplane_fetch) recompute_display_window();
        return;

    case reg::VPOSW:
        if (config_.interlaced_fields) long_field_ = (value & 0x8000) != 0;
        regs_[offset >> 1] = value;
        return;
    case reg::VHPOSW:
        // Horizontal beam-counter writes are currently stored only.
        regs_[offset >> 1] = value;
        return;

    default:
        break;
    }

    // Bitplane pointers: the high write starts the address, the low completes
    // it. Both halves are latched into the working pointer immediately, which
    // is what games rely on when they set pointers during the vertical blank.
    const bool aga_planes = config_.aga_palette || config_.aga_bitplane_fetch;
    if (offset >= reg::BPL1PTH && offset < reg::BPL1PTH + (aga_planes ? 32 : 24)) {
        regs_[offset >> 1] = value;
        const u32 plane = (offset - reg::BPL1PTH) / 4;
        bpl_pointer_[plane] = combine_pointer(regs_[(reg::BPL1PTH + plane * 4) >> 1],
                                              regs_[(reg::BPL1PTL + plane * 4) >> 1]);
        return;
    }
    if (offset >= reg::SPR0PTH && offset < reg::SPR0PTH + 32) {
        regs_[offset >> 1] = value;
        const u32 index = (offset - reg::SPR0PTH) / 4;
        sprites_[index].pointer = combine_pointer(regs_[(reg::SPR0PTH + index * 4) >> 1],
                                                  regs_[(reg::SPR0PTL + index * 4) >> 1]);
        return;
    }
    if (offset >= reg::SPR0POS && offset < reg::SPR0POS + 64) {
        sprite_row_dirty_ = true;
        regs_[offset >> 1] = value;
        const u32 index = (offset - reg::SPR0POS) / 8;
        Sprite& sprite = sprites_[index];
        if ((offset - reg::SPR0POS) % 8 <= 2) sprite_compare_dma(sprite);
        switch ((offset - reg::SPR0POS) % 8) {
        case 0: sprite.pos = value; break;
        case 2:
            sprite.ctl = value;
            sprite.armed = false;   // writing SPRxCTL disarms the sprite
            break;
        case 4: sprite.data_a = value; sprite.armed = true; break;
        case 6: sprite.data_b = value; break;
        default: break;
        }
        if ((offset - reg::SPR0POS) % 8 <= 2) {
            sprite.start_line = static_cast<u32>(((sprite.ctl & 0x04) << 6) |
                                                 ((sprite.pos >> 8) & 0xff));
            sprite.stop_line = static_cast<u32>(((sprite.ctl & 0x02) << 7) |
                                                ((sprite.ctl >> 8) & 0xff));
            sprite.x = static_cast<u32>(((sprite.pos & 0xff) << 1) | (sprite.ctl & 1));
            sprite.attached = (sprite.ctl & 0x80) != 0;
            sprite_compare_dma(sprite);
        }
        return;
    }
    if (offset >= reg::AUD0LCH && offset < reg::AUD0LCH + 64) {
        regs_[offset >> 1] = value;
        const u32 channel = (offset - reg::AUD0LCH) / 16;
        AudioChannel& audio = audio_[channel];
        switch ((offset - reg::AUD0LCH) % 16) {
        case 0: case 2:
            audio.location = combine_pointer(regs_[(reg::AUD0LCH + channel * 16) >> 1],
                                             regs_[(reg::AUD0LCL + channel * 16) >> 1]);
            break;
        case 4: audio.length = value; break;
        case 6: audio.period = value; break;
        case 8: {
            const u16 volume = value & 64 ? 64 : value & 63;
            if (volume != audio.volume) flush_audio_span(now_);
            audio.volume = volume;
            break;
        }
        case 10: audio.sample = value; break;
        default: break;
        }
        return;
    }

    regs_[offset >> 1] = value;
}

// ---------------------------------------------------------------------------
// Interrupts
// ---------------------------------------------------------------------------

void Chipset::raise_interrupt(u16 bits) {
    regs_[reg::INTREQ >> 1] = static_cast<u16>(regs_[reg::INTREQ >> 1] | bits);
    update_interrupts();
}

void Chipset::request_cia_interrupt(u16 line) {
    if (config_.cia_paula_irq_delay) cia_paula_pending_ |= line;
    else raise_interrupt(line);
}

void Chipset::update_interrupts() {
    const u16 enable = regs_[reg::INTENA >> 1];
    const u16 request = regs_[reg::INTREQ >> 1];
    if (!(enable & INTF_INTEN)) {
        pending_level_ = 0;
        return;
    }
    const u16 active = static_cast<u16>(enable & request & 0x3fff);
    u8 level = 0;
    for (unsigned bit = 0; bit < 14; ++bit) {
        if (active & (1u << bit)) level = std::max(level, interrupt_level_for_bit(bit));
    }
    pending_level_ = level;
}

u32 Chipset::acknowledge_interrupt(u8 level) {
    // The Amiga autovectors: level n takes vector 24 + n. Acknowledging does
    // not clear INTREQ; the handler is expected to write it.
    return 24u + level;
}

// ---------------------------------------------------------------------------
// Beam and scheduling
// ---------------------------------------------------------------------------

MasterTick Chipset::next_event_time() const {
    // The chipset has something to do on every colour clock, so there is no
    // useful way to skip ahead. Returning the next colour clock keeps the CPU
    // and the hardware in step, which is the whole point (rule 19).
    return now_ + kCpuCyclesPerColourClock;
}

void Chipset::run_until(MasterTick target) {
    if (!draws_scanline()) {
        const auto clocks = target > now_ ? (target - now_) / kCpuCyclesPerColourClock : 0;
        if (clocks >= 2 && clocks < colour_clocks_per_line_ - hpos_ &&
            !blitter_.active && !disk_.dma_active && !disk_spinning() &&
            copper_inactive_until_line_end() &&
            (audio_next_event_ >= now_ + clocks * kCpuCyclesPerColourClock ||
             (!on_audio_clock_ && !audio_span_observes_guest_))) {
            // Copper, blitter and disk stay idle over this cropped span.
            // Use the cropped polling clock path, including due audio and CIA steps.
            for (u32 i = 0; i < clocks; ++i) {
                step_colour_clock<true>();
                now_ += kCpuCyclesPerColourClock;
            }
            return;
        }
    }
    while (now_ + kCpuCyclesPerColourClock <= target) {
        step_colour_clock();
        now_ += kCpuCyclesPerColourClock;
    }
}

u32 Chipset::advance_scanout_poll(M68kState& cpu, u32 instruction_ticks, u32 minimum, u32 limit,
                                GuestAddr write_address, u32 write_size) {
    assert(runtime_.hardware_ == this);
    assert(instruction_ticks && instruction_ticks % kCpuCyclesPerColourClock == 0);
    assert(cpu.cycles >= now_ && cpu.cycles - now_ < kCpuCyclesPerColourClock);
    if (!discard_cropped_bitplane_data_ || blitter_.active ||
        disk_.dma_active || disk_spinning() ||
        !copper_inactive_until_line_end() ||
        pending_level_ == 7 || pending_level_ > cpu.int_mask)
        return 0;

    // Line boundaries can latch sprite DMA or invoke the frame callback.
    const auto line_end = now_ + (colour_clocks_per_line_ - 1 - hpos_) * kCpuCyclesPerColourClock;
    if (line_end <= cpu.cycles) return 0;
    limit = static_cast<u32>(std::min<MasterTick>(limit, (line_end - cpu.cycles) / instruction_ticks));
    if (!limit || limit < minimum) return 0;

    const u32 stride = instruction_ticks / kCpuCyclesPerColourClock;
    if (audio_next_event_ < now_ + limit * instruction_ticks &&
        !audio_reads_disjoint(limit * stride, write_address, write_size)) {
        if (audio_next_event_ <= cpu.cycles) return 0;
        limit = static_cast<u32>((audio_next_event_ - cpu.cycles) / instruction_ticks);
        if (!limit || limit < minimum) return 0;
    }
    const u32 start = hpos_;
    const u32 clocks = limit * stride;
    const u32 stop = start + clocks;
    const bool scanout = draws_scanline();
    if (scanout && !bitplane_reads_disjoint(stop, write_address, write_size)) return 0;
    const bool draw_pixels = scanout && vpos_ - display_.view_y0 < display_.view_h;
    const auto run = [&]<bool DeferCia>() {
        if (draw_pixels) run_poll_scanline<DeferCia, true>(stop, stride, cpu.int_mask);
        else run_poll_scanline<DeferCia, false>(stop, stride, cpu.int_mask);
    };
    const u32 eclocks = (cia_divider_ + clocks) / kCiaTicksPerColourClock;
    if (eclocks >= 3 && cia_can_defer_eclocks(eclocks)) {
        run.template operator()<true>();
        // A TOD IRQ can end the polling window early. Count only the
        // E-clocks that actually elapsed before returning to the CPU.
        const u32 elapsed = cia_divider_ + hpos_ - start;
        cia_account_eclocks(elapsed / kCiaTicksPerColourClock);
        cia_divider_ = elapsed % kCiaTicksPerColourClock;
    } else {
        run.template operator()<false>();
    }
    const u32 retired = (hpos_ - start) / stride;
    cpu.cycles += retired * instruction_ticks;
    runtime_.pending_level_ = pending_level_;
    runtime_.hardware_deadline_ = next_event_time();
    return retired;
}

template<bool DeferCia, bool DrawPixels>
void Chipset::run_poll_scanline(u32 stop, u32 stride, u8 interrupt_mask) {
    const u32 start = hpos_;
    u32 tod = colour_clocks_per_line_;
    if (hpos_ <= 35 && !(regs_[reg::BPLCON0 >> 1] & 2)) {
        const u32 vsync_end = config_.standard == VideoStandard::Pal ? 5 : 6;
        tod = hpos_ <= 18 && vpos_ == vsync_end ? 18u : 35u;
    }
    const auto next_audio_clock = [&] {
        const auto delay = audio_next_event_ > now_ ? audio_next_event_ - now_ : 0;
        return hpos_ + static_cast<u32>(std::min<MasterTick>(delay / kCpuCyclesPerColourClock,
                                                           colour_clocks_per_line_));
    };
    u32 audio_clock = 0;
    if constexpr (!DrawPixels) audio_clock = next_audio_clock();
    while (hpos_ < stop) {
        if constexpr (!DrawPixels) {
            // Between device events this cropped line has no pixels to draw.
            if (!cia_paula_pending_) {
                u32 next = std::min({stop, tod, bitplane_fetch_hpos_, audio_clock});
                if constexpr (!DeferCia)
                    next = std::min(next, hpos_ + (kCiaTicksPerColourClock - 1 - cia_divider_));
                const u32 elapsed = next - hpos_;
                hpos_ = next;
                if constexpr (!DeferCia) cia_divider_ += elapsed;
                now_ += elapsed * kCpuCyclesPerColourClock;
                if (hpos_ == stop) break;
            }
            if (hpos_ == tod) tod = tod == 18 ? 35u : colour_clocks_per_line_;
        }
        step_colour_clock<true, DeferCia, DrawPixels>();
        now_ += kCpuCyclesPerColourClock;
        if constexpr (!DrawPixels) {
            if (hpos_ > audio_clock) audio_clock = next_audio_clock();
        }
        if (pending_level_ == 7 || pending_level_ > interrupt_mask) {
            const u32 elapsed = hpos_ - start;
            stop = start + ((elapsed + stride - 1) / stride) * stride;
        }
    }
}

template<bool Polling, bool DeferCia, bool DrawPixels>
void Chipset::step_colour_clock() {
    static_assert((!DeferCia && !DrawPixels) || Polling);
    // Publish requests from the previous edge before this clock can create
    // any new ones. Reading ICR during the interval does not cancel them.
    if (const u16 pending = cia_paula_pending_) {
        cia_paula_pending_ = 0;
        raise_interrupt(pending);
    }
    const u16 dmacon = regs_[reg::DMACON >> 1];
    const bool master = (dmacon & DMAF_MASTER) != 0;

    // Fixed non-interlaced OCS sync sources from original custom.c:
    // CIAB at HSYNC end; CIAA at VSYNC end (PAL line5, NTSC line6).
    // External resync disables these sources without a genlock input.
    // Original E-clock synchronization/delayed delivery is not modeled here.
    if (!(regs_[reg::BPLCON0 >> 1] & 2)) {
        if (hpos_ == 35) cia_tod_pulse(cia_b_, false);
        const u32 vsync_end = config_.standard == VideoStandard::Pal ? 5 : 6;
        if (hpos_ == 18 && vpos_ == vsync_end) cia_tod_pulse(cia_a_, true);
    }

    if constexpr (!Polling) {
        // The Copper owns the odd colour clocks of each line.
        if (master && (dmacon & DMAF_COPPER) && (hpos_ & 1) && hpos_ >= copper_wait_hpos_)
            copper_step();

        // The blitter uses whatever DMA slots are left.
        if (master && (dmacon & DMAF_BLITTER) && blitter_.active) blitter_run();
        if (disk_spinning()) clock_disk_index();
        if (master && (dmacon & DMAF_DISK) && disk_.dma_active) disk_step();
    }

    if (hpos_ == bitplane_fetch_hpos_) step_bitplane_fetch(master && (dmacon & DMAF_RASTER));
    if constexpr (DrawPixels) {
        shift_out_pixels();
    } else if constexpr (!Polling) {
        if (draws_scanline()) shift_out_pixels();
    }
    if (now_ >= audio_next_event_) audio_step();

    if constexpr (!DeferCia) {
        if (++cia_divider_ >= kCiaTicksPerColourClock) {
            cia_divider_ = 0;
            cia_step();
        }
    }

    ++hpos_;
    if constexpr (Polling) return;
    if (hpos_ >= colour_clocks_per_line_) {
        hpos_ = 0;
        end_line();
        if (++vpos_ >= lines_per_frame_) {
            vpos_ = 0;
            ++frames_;
            flush_audio_span(now_ + kCpuCyclesPerColourClock);
            if (on_frame_) on_frame_(frame_);
            begin_frame();
        }
        begin_line();
    }
}

void Chipset::begin_frame() {
    if (config_.interlaced_fields && (regs_[reg::BPLCON0 >> 1] & BPLCON0_LACE))
        long_field_ = !long_field_;

    // Wide-fetch AGA keeps working DMA pointers across frames until rewritten.
    if (!config_.aga_bitplane_fetch || config_.widescreen.enabled) {
        for (u32 plane = 0; plane < 8; ++plane) {
            bpl_pointer_[plane] = combine_pointer(regs_[(reg::BPL1PTH + plane * 4) >> 1],
                                                  regs_[(reg::BPL1PTL + plane * 4) >> 1]);
        }
    }

    configure_frame_view();

    // Vertical blank interrupt. Raised at the top of the frame, which is what
    // every Amiga game's main loop waits for.
    raise_interrupt(INTF_VERTB);

    // Copper restarts from COP1LC every frame.
    strobe_copper(reg::COPJMP1);

    begin_line();
}

void Chipset::configure_frame_view() {
    // Fix the rendered rectangle for the whole frame.
    recompute_display_window();

    // Widening the window to the left means starting each row further back in
    // the game's own bitmap. Without this the extra columns on the left would
    // show data belonging further right, and the picture would tear.
    if (config_.widescreen.enabled && display_.extra_left_words > 0) {
        const u32 back = display_.extra_left_words * 2;
        for (u32 plane = 0; plane < 8; ++plane)
            bpl_pointer_[plane] = (bpl_pointer_[plane] - back) & kDmaAddressMask;
    }

    const u32 extra_left = display_.extra_left_px;
    const u32 extra_right = display_.extra_right_px;

    u32 x0 = display_.diw_start_x > extra_left ? display_.diw_start_x - extra_left : 0;
    u32 x1 = std::min(display_.diw_stop_x + extra_right, kLoresPixelsPerLine);
    if (x1 <= x0) x1 = x0 + 1;

    // Record what the view actually gained, so a port can tell the difference
    // between what it asked for and what the raster allowed.
    display_.extra_left_px = display_.diw_start_x - x0;
    display_.extra_right_px = x1 - std::min(display_.diw_stop_x, x1);

    if (config_.interlaced_fields && (regs_[reg::BPLCON0 >> 1] & BPLCON0_LACE)) {
        // The previous field's final DIW can be narrower than the window at
        // the beginning of the next field. Expand only the output surface.
        x0 = 0;
        x1 = kLoresPixelsPerLine;
    }

    display_.view_x0 = x0;
    display_.view_y0 = display_.diw_start_y;
    display_.view_w = x1 - x0;
    display_.view_h = display_.diw_stop_y > display_.diw_start_y
                          ? display_.diw_stop_y - display_.diw_start_y
                          : 1;
    update_shifter_bounds();

    // Two framebuffer columns per lores pixel, so hires loses nothing.
    const u32 fb_width = display_.view_w * 2;
    if (frame_.width != fb_width || frame_.height != display_.view_h)
        frame_.resize(fb_width, display_.view_h);

}

void Chipset::begin_line() {
    schedule_copper_wait();
    display_.fetched_words = 0;
    display_.fetching = false;
    display_.out_x = 0;
    last_index_ = 0;
    last_index_valid_ = false;
    chunky_indices_valid_ = false;
    sprite_row_dirty_ = true;
    schedule_bitplane_fetch(hpos_);
    for (u32 plane = 0; plane < 8; ++plane) {
        shift_[plane] = 0;
        aga_shift_high_[plane] = 0;
        aga_shift_older_[plane] = 0;
        shift_count_[plane] = 0;
    }
    latch_sprite_dma();
}

void Chipset::end_line() {
    step_pot_inputs(true);
    // Apply the bitplane modulos once per line, on the lines that fetched.
    const bool displaying = vpos_ >= display_.diw_start_y && vpos_ < display_.diw_stop_y;
    if (!displaying || display_.fetched_words == 0) return;

    const s16 mod1 = static_cast<s16>(regs_[reg::BPL1MOD >> 1]);
    const s16 mod2 = static_cast<s16>(regs_[reg::BPL2MOD >> 1]);
    // Widening the fetch window advances each pointer further per line. To
    // keep the row stride the game intended, take that back out of the
    // modulo; see docs/widescreen.md.
    const s32 correction =
        config_.widescreen.compensate_modulo
            ? -static_cast<s32>(display_.extra_words) * 2
            : 0;

    const u16 fmode = config_.aga_bitplane_fetch ? regs_[reg::FMODE >> 1] : 0;
    const u32 byte_mask = (bitplane_fetch_words() * 2 - 1) & ~1u;
    const bool alternate_by_line = (fmode & 0x4000) != 0;
    for (u32 plane = 0; plane < bitplane_dma_planes(); ++plane) {
        const bool second = (alternate_by_line ? (display_.diw_start_y ^ vpos_ ^ 1) : plane) & 1;
        s32 modulo = (second ? mod2 : mod1) + correction;
        if (config_.aga_bitplane_fetch) {
            modulo &= ~1;
            // AGA drops the carry out of the pointer's low DMA lane bits.
            if ((bpl_pointer_[plane] & byte_mask) + (static_cast<u32>(modulo) & byte_mask) > byte_mask)
                modulo -= static_cast<s32>(byte_mask + 2);
        }
        bpl_pointer_[plane] = (bpl_pointer_[plane] + static_cast<u32>(modulo)) & kDmaAddressMask;
    }
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void Chipset::set_joystick(unsigned port, bool up, bool down, bool left, bool right,
                           bool fire) {
    if (port > 1) return;

    // JOYxDAT holds two quadrature counters, and a digital joystick presents
    // itself as particular bit patterns within them. Games decode it as:
    //
    //     right = bit 1            left = bit 9
    //     down  = bit 1 xor bit 0  up   = bit 9 xor bit 8
    //
    // so the pairs run 00 neutral, 11 right/left, 01 down/up, 10 both.
    const unsigned bit1 = right ? 1u : 0u;
    const unsigned bit0 = down ? (bit1 ^ 1u) : bit1;
    const unsigned bit9 = left ? 1u : 0u;
    const unsigned bit8 = up ? (bit9 ^ 1u) : bit9;

    // Original joymousecounter retains the upper counter bits and accounts for
    // the 0<->3 phase crossing rather than replacing a whole counter with DIR.
    const auto axis = [](u8 old, u8 phase) {
        u8 base = old & 0xfc;
        if (phase == 3 && (old & 3) == 0) base = static_cast<u8>(base - 4);
        else if (phase == 0 && (old & 3) == 3) base = static_cast<u8>(base + 4);
        return static_cast<u8>(base | phase);
    };
    const auto x = axis(static_cast<u8>(joy_dat_[port]), static_cast<u8>((bit1 << 1) | bit0));
    const auto y = axis(static_cast<u8>(joy_dat_[port] >> 8), static_cast<u8>((bit9 << 1) | bit8));
    joy_dat_[port] = static_cast<u16>(x | static_cast<u16>(y) << 8);
    if (port == 0) { mouse_x_ = x; mouse_y_ = y; }
    joy_fire_[port] = fire;
}

void Chipset::set_mouse(int dx, int dy, bool left_button, bool right_button) {
    // The mouse is on port 0, and JOY0DAT is a pair of free-running 8-bit
    // counters rather than a position. A game reads it every frame and takes
    // the difference, so movement has to accumulate and wrap.
    mouse_x_ = static_cast<u8>(mouse_x_ + dx);
    mouse_y_ = static_cast<u8>(mouse_y_ + dy);
    joy_dat_[0] = static_cast<u16>((static_cast<u16>(mouse_y_) << 8) | mouse_x_);

    joy_fire_[0] = left_button;
    pot_input_.ports[0].mouse = true;
    pot_input_.ports[0].axes[1].pressed = right_button;
}

bool Chipset::import_original_joy_counters(const std::array<u16, 2>& counters) {
    if (now_ || frames_) return false;
    joy_dat_[0] = counters[0]; joy_dat_[1] = counters[1];
    mouse_x_ = static_cast<u8>(counters[0]);
    mouse_y_ = static_cast<u8>(counters[0] >> 8);
    return true;
}

void Chipset::set_key(u8 raw_code, bool pressed) {
    // The keyboard arrives as a serial stream into CIA-A. One byte carries
    // the code and an up/down flag, rotated left by one and inverted, because
    // every handler reads SDR and undoes exactly that:
    //
    //     move.b  ciaasdr,d0
    //     not.b   d0
    //     ror.b   #1,d0          ; bit 7 set means the key was released
    //
    // so the code has to survive that sequence and come back out intact.
    const u8 flagged =
        static_cast<u8>((raw_code & 0x7f) | (pressed ? 0x00 : 0x80));
    const u8 rotated = static_cast<u8>((flagged << 1) | (flagged >> 7));
    key_queue_.push_back(static_cast<u8>(~rotated));
    deliver_next_key();
}

void Chipset::deliver_next_key() {
    // Only one code fits in the serial register. Handing over a second before
    // the game has read the first would lose a keypress, so the queue waits.
    if (key_in_flight_ || key_queue_.empty()) return;
    cia_a_sdr_ = key_queue_.front();
    key_queue_.erase(key_queue_.begin());
    key_in_flight_ = true;
    cia_a_.icr_data = static_cast<u8>(cia_a_.icr_data | 0x08);   // ICR_SP
    cia_rethink_interrupt(cia_a_, true);
}

int Chipset::slack_words(unsigned playfield) const {
    // How many extra words per line the game's own modulo leaves. A bitmap
    // wider than the display window shows up here as positive slack.
    const s16 modulo = static_cast<s16>(playfield == 0 ? regs_[reg::BPL1MOD >> 1]
                                                       : regs_[reg::BPL2MOD >> 1]);
    return modulo / 2;
}

} // namespace arecomp
