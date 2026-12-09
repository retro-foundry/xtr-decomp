#pragma once

#include "chunky.hpp"
#include "driver_art.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>

namespace xtr {
using IndexedScreen = std::array<std::uint8_t, width * screen_height>;

template <int W, int H>
void stamp(IndexedScreen& dest, int x, int y, const std::uint8_t* source) noexcept {
    for (int row = 0; row < H; ++row)
        std::copy_n(source + row * W, W, dest.data() + (y + row) * width + x);
}

class DriverArt {
public:
    explicit DriverArt(const std::filesystem::path& directory);

    void draw_season_driver(IndexedScreen& indices, unsigned driver) const noexcept {
        const auto art = sources();
        xtr_draw_season_driver(indices.data(), &art, driver);
    }

    void draw(IndexedScreen& indices, const XtrDriverGrid& grid) const noexcept {
        const auto art = sources();
        xtr_draw_driver_grid(indices.data(), &art, &grid);
    }

private:
    XtrDriverArt sources() const noexcept {
        return {portrait_.data(), vehicle_.data(), name_.data(), markers_.data(), inactive_.data(), confirmed_.data()};
    }

    std::array<std::uint8_t, XTR_DRIVER_PORTRAIT_BYTES> portrait_;
    std::array<std::uint8_t, XTR_DRIVER_VEHICLE_BYTES> vehicle_;
    std::array<std::uint8_t, XTR_DRIVER_NAME_BYTES> name_;
    std::array<std::uint8_t, XTR_DRIVER_MARKER_BYTES> markers_;
    std::array<std::uint8_t, XTR_DRIVER_PANEL_BYTES> inactive_, confirmed_;
};
}
