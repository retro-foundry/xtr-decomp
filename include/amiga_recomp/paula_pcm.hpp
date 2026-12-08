#pragma once

#include <algorithm>
#include <array>
#include <vector>

#include "amiga_recomp/chipset.hpp"

namespace arecomp {

// Integrate the constant Paula outputs over each host sample interval.
class PaulaStereoPcm {
public:
    explicit PaulaStereoPcm(u32 sample_rate)
        : sample_rate_(sample_rate) {
        samples.reserve((sample_rate_ / 50 + 2) * 2);
    }

    void mix(const std::array<PaulaChannelState, 4>& channels, u32 clocks) {
        std::array<s32, 4> levels;
        for (unsigned i = 0; i < levels.size(); ++i)
            levels[i] = static_cast<s32>(channels[i].output) * channels[i].volume;

        u64 remaining = static_cast<u64>(clocks) * sample_rate_;
        while (remaining) {
            const u32 consumed = static_cast<u32>(std::min<u64>(remaining, clock_rate - phase_));
            for (unsigned i = 0; i < levels.size(); ++i)
                areas_[i] += static_cast<s64>(levels[i]) * consumed;
            phase_ += consumed;
            remaining -= consumed;
            if (phase_ != clock_rate) continue;

            std::array<s32, 4> average;
            for (unsigned i = 0; i < average.size(); ++i)
                average[i] = static_cast<s32>(areas_[i] / clock_rate);
            areas_.fill(0);
            phase_ = 0;
            // Paula stereo pairing and the original reference host's gain.
            samples.push_back(static_cast<s16>(4 * (average[0] + average[3]) / 3));
            samples.push_back(static_cast<s16>(4 * (average[1] + average[2]) / 3));
        }
    }

    std::vector<s16> samples;

private:
    static constexpr u32 clock_rate = kCpuClockPal / kCpuCyclesPerColourClock;
    u32 sample_rate_;
    std::array<s64, 4> areas_{};
    u32 phase_ = 0;
};

} // namespace arecomp
