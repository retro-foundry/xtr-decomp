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

    void install(abi::CallbackIO& io) { require(xtr_race_audio_install(&audio_, &io.memory().native_data())); }
    void update(abi::CallbackIO& io) { require(xtr_race_audio_schedule(&audio_, &io.memory().native_data())); }
    void commit(abi::CallbackIO& io) { require(xtr_race_audio_commit(&audio_, &io.memory().native_data())); }
    void reset() noexcept { xtr_race_audio_reset(&audio_); }
    void relinquish_physical(unsigned mask) noexcept { xtr_race_audio_relinquish(&audio_, mask); }

    Field mix(const abi::HostStorage& memory, bool playing) {
        Field field;
        xtr_race_audio_mix(&audio_, &memory.native_data(), playing, field.data());
        return field;
    }

private:
    static void require(XtrRaceAudioResult result) {
        if (result.error) throw abi::FatalError{result.error, result.address};
    }
    XtrRaceAudio audio_{};
};
}
