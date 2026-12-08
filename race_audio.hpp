#pragma once

#include "amiga_recomp/runtime.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace xtr {

// The original game still owns sample selection, voice priority and engine
// pitch. Only its final four sample outputs are replaced by native PCM.
class RaceAudio {
public:
    static constexpr unsigned sample_rate = 48000;
    using Field = std::array<std::int16_t, (sample_rate / 50) * 2>;
    static constexpr arecomp::u32 mailbox = 0xa00000;

    void install(arecomp::Runtime& rt) {
        reset();
        for (unsigned i = 0; i < voices_.size(); ++i) {
            rt.write32(0x9202e2 + 4 * i, slot(i));
            rt.write16(slot(i) + 4, 0);
            rt.write16(slot(i) + 6, 0);
        }
    }

    void reset() noexcept {
        for (auto& voice : voices_) voice.sample.clear();
    }

    void commit(arecomp::Runtime& rt) {
        using namespace arecomp;
        if (!rt.read16(0x9202fe)) return;
        const auto pending = rt.read16(0x9202fc);
        for (unsigned i = 0; i < voices_.size(); ++i) {
            if (!(pending & (1u << i))) continue;
            const auto channel = rt.read32(0x9202d2 + 4 * i);
            const auto sample = rt.read32(channel + 2);
            const auto address = rt.read32(sample);
            const auto words = rt.read16(sample + 4);
            const auto period = rt.read16(sample + 8);
            auto& voice = voices_[i];
            voice.sample.resize(words * 2u);
            for (u32 pos = 0; pos < voice.sample.size();) {
                const auto offset = address + pos;
                const auto n = std::min<u32>(words * 2u - pos, GuestMemory::kPageSize - (offset & GuestMemory::kPageMask));
                const auto* bytes = rt.memory().host_ptr(offset);
                if (!bytes || !rt.memory().is_ram(offset)) throw FatalError{"invalid XTR sound sample data", offset};
                std::copy_n(bytes, n, voice.sample.data() + pos);
                pos += n;
            }
            voice.gain = std::min<unsigned>(rt.read16(sample + 6), 64);
            voice.phase = 0;
            // The original reloads a one-word silence loop after one-shots.
            // The ordinary scheduler also writes 1 here to retire an engine.
            rt.write16(slot(i) + 4, rt.read8(channel) & 8 ? 1 : words);
            rt.write16(slot(i) + 6, period);
        }
        rt.write16(0x9202fc, 0);
        rt.write16(0x9202fe, 0);
        rt.write8(0x920301, 0);
    }

    Field mix(const arecomp::GuestMemory& memory, bool playing) {
        Field result{};
        if (!playing) return result;
        std::array<arecomp::u64, 4> step{};
        std::array<bool, 4> loop{};
        for (unsigned i = 0; i < voices_.size(); ++i) {
            if (voices_[i].sample.empty()) continue;
            const auto period = memory.peek16(slot(i) + 6);
            if (period) step[i] = (3546895ull << 32) / (arecomp::u64(sample_rate) * period);
            loop[i] = memory.peek16(slot(i) + 4) > 1;
        }
        for (unsigned frame = 0; frame < result.size(); frame += 2) {
            std::array<int, 2> stereo{};
            for (unsigned i = 0; i < voices_.size(); ++i) {
                auto& voice = voices_[i];
                if (voice.sample.empty() || !step[i]) continue;
                const int byte = voice.sample[voice.phase >> 32];
                const int signed_sample = byte < 128 ? byte : byte - 256;
                stereo[i == 1 || i == 2] += signed_sample * static_cast<int>(voice.gain);
                voice.phase += step[i];
                const auto end = arecomp::u64(voice.sample.size()) << 32;
                if (voice.phase >= end) {
                    if (loop[i]) voice.phase %= end;
                    else voice.sample.clear();
                }
            }
            for (unsigned side = 0; side < stereo.size(); ++side)
                result[frame + side] = static_cast<std::int16_t>(stereo[side] * 2);
        }
        return result;
    }

private:
    // Soft voice records for the original scheduler's period/length updates.
    // These live in ordinary RAM, not in a custom-chip address space.
    static constexpr arecomp::u32 slot(unsigned i) noexcept { return mailbox + i * 16; }
    struct Voice {
        std::vector<arecomp::u8> sample;
        arecomp::u64 phase{};
        unsigned gain{};
    };
    std::array<Voice, 4> voices_{};
};
}
