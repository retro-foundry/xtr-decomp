#pragma once

#include "art_io.hpp"
#include "race_art_files.h"
#include "race_present.h"
#include "race_view.hpp"

namespace xtr {
using RacePixels = std::array<abi::u8, XTR_CHUNKY_PIXELS>;

// File loading and the C++ failure boundary for the native C presenter.
class LiveRaceDisplay {
public:
    explicit LiveRaceDisplay(const std::filesystem::path& art) {
        require_art(xtr_race_art_load(art_path_utf8(art).c_str(), &art_), art);
    }

    static std::size_t capture(const abi::HostStorage& ram, RacePixels& pixels) {
        std::size_t bytes = 0;
        require(xtr_race_present_capture(&ram.native_data(), pixels.data(), &bytes));
        return bytes;
    }

    void compose(Screen& screen, std::span<const std::uint8_t> pixels, const Palette& palette,
                 const abi::HostStorage& ram) const {
        require(xtr_race_present_draw(&ram.native_data(), &art_, pixels.data(), pixels.size(), palette.data(),
                                      screen.data()));
    }

private:
    static void require(XtrRacePresentResult result) {
        if (result.error) throw abi::FatalError{result.error, result.address};
    }
    XtrRaceArt art_{};
};
}
