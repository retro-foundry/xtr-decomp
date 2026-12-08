// Paula's four audio channels (AMIGA_RECOMP.md 23).
//
// Period counts colour clocks, so a channel's sample rate is
// 3546895 / period on PAL. Each channel fetches one word of sample data per
// two output samples and raises its interrupt when a buffer is exhausted,
// which is how games chain samples and drive music replayers.

#include "amiga_recomp/chipset.hpp"

#include <algorithm>
#include <limits>

namespace arecomp {

namespace {
constexpr u32 kDmaAddressMask = 0x001ffffe;
constexpr u32 kSampleAddressMask = kDmaAddressMask | 1;
constexpr u16 kAudioInterrupt[4] = {INTF_AUD0, INTF_AUD1, INTF_AUD2, INTF_AUD3};
constexpr u16 kAudioDma[4] = {DMAF_AUD0, DMAF_AUD1, DMAF_AUD2, DMAF_AUD3};
} // namespace

bool Chipset::import_original_silent_idle_audio(const std::array<std::vector<u8>, 4>& channels) {
    if (now_ || frames_ || (regs_[reg::DMACON >> 1] & 0x0f)) return false;
    for (const auto& channel : audio_) if (channel.dma_on) return false;
    auto imported = audio_;
    auto registers = regs_;
    for (unsigned i = 0; i < 4; ++i) {
        const auto& raw = channels[i];
        // state, volume, intreq2, dr/dsr flags; MAX_EV has no active deadline.
        if (raw.size() != 25 || raw[0] || raw[1] || raw[2] || raw[3] != 0x80 ||
            raw[20] != 255 || raw[21] != 255 || raw[22] != 255 || raw[23] != 255)
            return false;
        const auto word = [&](unsigned at) { return static_cast<u16>(raw[at] << 8 | raw[at+1]); };
        const auto pointer = [&](unsigned at) { return static_cast<u32>(word(at)) << 16 | word(at+2); };
        const u32 location = pointer(12), cursor = pointer(16);
        // Zero length/period hardware encodings need a separate native contract.
        if (!word(4) || !word(8) || (location | cursor) & ~kDmaAddressMask) return false;
        auto& channel = imported[i];
        channel.location = location; channel.pointer = cursor;
        channel.length = word(4); channel.words_left = word(6);
        channel.period = word(8); channel.volume = 0; channel.sample = word(10);
        channel.dma_on = false;
        // counter/output are not reconstructed from missing mixer history.
        // They remain inactive while volume=0 and DMA is off; DMA start resets
        // the native counter. Nonzero-volume or active source channels refuse.
        const unsigned base = (reg::AUD0LCH + i * 16) >> 1;
        registers[base] = word(12); registers[base+1] = word(14);
        registers[base+2] = channel.length; registers[base+3] = channel.period;
        registers[base+4] = channel.volume; registers[base+5] = channel.sample;
    }
    flush_audio_span(now_);
    audio_ = imported;
    audio_counters_until_ = audio_next_event_ = now_;
    regs_ = registers;
    return true;
}

bool Chipset::restore_active_audio_dma(const std::array<PaulaChannelState, 4>& channels) {
    const u16 dmacon = regs_[reg::DMACON >> 1];
    if ((dmacon & (DMAF_MASTER | 0xf)) != (DMAF_MASTER | 0xf)) return false;
    for (const auto& channel : channels) {
        if (!channel.dma_on || channel.location & ~kDmaAddressMask ||
            channel.pointer & ~kSampleAddressMask || channel.volume > 64 ||
            !channel.period || channel.counter <= 0 || channel.counter > channel.period ||
            !channel.words_left || channel.words_left > 65538)
            return false;
    }
    flush_audio_span(now_);
    audio_ = channels;
    audio_counters_until_ = audio_next_event_ = now_;
    for (unsigned i = 0; i < audio_.size(); ++i) {
        const auto& channel = audio_[i];
        const unsigned base = (reg::AUD0LCH + i * 16) >> 1;
        regs_[base] = static_cast<u16>(channel.location >> 16);
        regs_[base + 1] = static_cast<u16>(channel.location);
        regs_[base + 2] = channel.length;
        regs_[base + 3] = channel.period;
        regs_[base + 4] = channel.volume;
        regs_[base + 5] = channel.sample;
    }
    return true;
}

void Chipset::set_audio_span_callback(std::function<void(const std::array<PaulaChannelState, 4>&, u32)> fn,
                                      AudioSpanAccess access) {
    flush_audio_span(now_);
    on_audio_span_ = std::move(fn);
    audio_span_observes_guest_ = on_audio_span_ && access == AudioSpanAccess::unrestricted;
}

void Chipset::flush_audio_span(MasterTick end) {
    materialize_audio_counters(end);
    if (end <= audio_span_begin_) return;
    if (on_audio_span_) {
        const auto clocks = static_cast<u32>((end - audio_span_begin_) / kCpuCyclesPerColourClock);
        on_audio_span_(audio_, clocks);
    }
    audio_span_begin_ = end;
}

void Chipset::materialize_audio_counters(MasterTick end) const {
    if (end <= audio_counters_until_) return;
    const auto clocks = (end - audio_counters_until_) / kCpuCyclesPerColourClock;
    for (auto& channel : audio_) {
        if (channel.dma_on) channel.counter -= static_cast<s32>(clocks);
    }
    audio_counters_until_ = end;
}

u16 Chipset::audio_dma_channels(u16 control) {
    return (control & DMAF_MASTER) ? control & 0xf : 0;
}

bool Chipset::audio_reads_disjoint(u32 clocks, GuestAddr address, u32 size) const {
    if (audio_counters_observed_ || on_audio_clock_ || audio_span_observes_guest_) return false;
    const u16 enabled = audio_dma_channels(regs_[reg::DMACON >> 1]);
    if (!enabled || !size) return true;
    constexpr u32 chip_bytes = kSampleAddressMask + 1;
    if (address >= chip_bytes || size > chip_bytes - address ||
        (memory_.address_mask() & kSampleAddressMask) != kSampleAddressMask) return false;

    // Each channel can consume at most one byte per clock. Include both bytes
    // of any word fetched, from the current cursor or after a buffer reload.
    const u32 span = (clocks + 2) & ~1u;
    const auto disjoint = [&](u32 pointer) {
        const u32 first = pointer & ~1u;
        return first < chip_bytes && span <= chip_bytes - first &&
               (address + size <= first || address >= first + span);
    };
    for (u32 i = 0; i < audio_.size(); ++i) {
        if (!(enabled & kAudioDma[i])) continue;
        const auto& channel = audio_[i];
        if (!disjoint(channel.location) || (channel.dma_on && !disjoint(channel.pointer))) return false;
    }
    return true;
}

void Chipset::audio_step() {
    const u16 dma_mask = audio_dma_channels(regs_[reg::DMACON >> 1]);
    materialize_audio_counters(now_);

    u32 next = std::numeric_limits<u32>::max();
    for (u32 i = 0; i < 4; ++i) {
        AudioChannel& channel = audio_[i];
        const bool dma = (dma_mask & kAudioDma[i]) != 0;
        if (!dma) {
            if (channel.output) flush_audio_span(now_);
            channel.dma_on = false;
            channel.output = 0;
            continue;
        }
        if (!channel.dma_on) {
            channel.pointer = channel.location;
            channel.words_left = channel.length ? channel.length : 65536u;
            channel.counter = 1;
            raise_interrupt(kAudioInterrupt[i]);
        }
        channel.dma_on = true;
        if (--channel.counter > 0) {
            next = std::min(next, static_cast<u32>(channel.counter));
            continue;
        }
        channel.counter = channel.period ? channel.period : 65536;
        next = std::min(next, static_cast<u32>(channel.counter));
        s8 output;
        if (channel.pointer & 1) {
            output = static_cast<s8>(channel.sample);
            channel.pointer = (channel.pointer + 1) & kSampleAddressMask;
            --channel.words_left;
        } else {
            if (channel.words_left == 0) {
                channel.pointer = channel.location;
                channel.words_left = channel.length ? channel.length : 65536u;
                raise_interrupt(kAudioInterrupt[i]);
            }
            channel.sample = memory_.peek16(channel.pointer);
            output = static_cast<s8>(channel.sample >> 8);
            ++channel.pointer;
        }
        if (output != channel.output) {
            flush_audio_span(now_);
            channel.output = output;
        }
    }
    audio_counters_until_ = now_ + kCpuCyclesPerColourClock;
    // A span callback can write DMACON while we are processing this clock.
    // Apply the new mask on the next clock, after finishing this one.
    if (audio_counters_observed_ || on_audio_clock_ ||
        audio_dma_channels(regs_[reg::DMACON >> 1]) != dma_mask)
        next = 1;
    constexpr auto never = std::numeric_limits<MasterTick>::max();
    const auto delay = static_cast<MasterTick>(next) * kCpuCyclesPerColourClock;
    audio_next_event_ = next == std::numeric_limits<u32>::max() || delay > never - now_
        ? never : now_ + delay;
    if (on_audio_clock_) on_audio_clock_(audio_);
}

} // namespace arecomp
