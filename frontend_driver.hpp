#pragma once

#include "chunky.hpp"
#include "driver_art.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>

namespace xtr {
class DriverArt {
public:
    explicit DriverArt(const std::filesystem::path& directory);

    XtrDriverArt sources() const noexcept {
        return {portrait_.data(), vehicle_.data(), name_.data(), markers_.data(), inactive_.data(), confirmed_.data()};
    }

private:
    std::array<std::uint8_t, XTR_DRIVER_PORTRAIT_BYTES> portrait_;
    std::array<std::uint8_t, XTR_DRIVER_VEHICLE_BYTES> vehicle_;
    std::array<std::uint8_t, XTR_DRIVER_NAME_BYTES> name_;
    std::array<std::uint8_t, XTR_DRIVER_MARKER_BYTES> markers_;
    std::array<std::uint8_t, XTR_DRIVER_PANEL_BYTES> inactive_, confirmed_;
};
}
