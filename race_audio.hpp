#pragma once

#include "native_callback.hpp"
#include "race_audio.h"

#include <array>

namespace xtr {
// Lifetime and error adapter for the C race audio implementation.
class RaceAudio {
public:
    static constexpr unsigned sample_rate = XTR_RACE_PCM_RATE;
    using Field = std::array<std::int16_t, XTR_RACE_PCM_SAMPLES>;

    RaceAudio() = default;
    ~RaceAudio() { xtr_race_audio_destroy(&audio_); }
    RaceAudio(const RaceAudio&) = delete;
    RaceAudio& operator=(const RaceAudio&) = delete;

    XtrRaceAudio& native_data() noexcept { return audio_; }

    void mix(const abi::HostStorage& memory, bool playing, std::int16_t* pcm) {
        xtr_race_audio_mix(&audio_, &memory.native_data(), playing, pcm);
    }

private:
    XtrRaceAudio audio_{};
};
}
