#pragma once

#include "frontend_art.hpp"
#include "race_present.h"
#include "race_view.hpp"

namespace xtr {
using RacePixels = std::array<abi::u8, XTR_CHUNKY_PIXELS>;

// File loading and the C++ failure boundary for the native C presenter.
class LiveRaceDisplay {
public:
    explicit LiveRaceDisplay(const std::filesystem::path& art) {
        std::span<std::uint8_t> hud(art_.hud), lights(art_.lights), items(art_.items);
        load_exact_file(art / "race-hud.idx", hud);
        load_exact_file(art / "race-countdown.idx", lights);
        load_exact_file(art / "race-items.idx", items);
        std::array<std::uint8_t, XTR_LIGHT_COLOURS * 3> rgb;
        load_exact_file(art / "race-countdown.rgb", rgb);
        xtr_race_present_light_palette(&art_, rgb.data());
    }

    static void start_palette(const abi::HostStorage& ram, Palette& palette) {
        require(xtr_race_present_palette(&ram.native_data(), palette.data()));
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
