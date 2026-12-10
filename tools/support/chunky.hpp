#pragma once

#include "chunky_frame.h"

#include <array>
#include <cstdint>
#include <span>

namespace xtr {
inline constexpr int width = XTR_CHUNKY_WIDTH;
inline constexpr int road_height = 209;
inline constexpr int screen_height = XTR_CHUNKY_HEIGHT;
inline constexpr int road_top = screen_height - road_height;

using IndexedRoad = std::array<std::uint8_t, width * road_height>;
using Palette = std::array<std::uint32_t, 256>;
using Screen = std::array<std::uint32_t, width * screen_height>;
inline constexpr std::size_t hud_art_size = XTR_HUD_ART_BYTES;
inline constexpr std::size_t overlay_size = screen_height * 3 + hud_art_size;
using HudArt = std::span<const std::uint8_t, hud_art_size>;
using OverlayArt = std::span<const std::uint8_t, overlay_size>;

using Hud = XtrHudValues;

inline IndexedRoad read_road(std::span<const std::uint8_t, width * road_height> source) {
    IndexedRoad frame{};
    xtr_chunky_read_lanes(frame.data(), source.data(), source.size());
    return frame;
}

inline void compose(Screen& screen, const IndexedRoad& road, const Palette& palette,
                    OverlayArt art, Hud hud) {
    for (int y = 0; y < screen_height; ++y) {
        const auto* const rgb = art.data() + y * 3;
        const std::uint32_t sky = std::uint32_t(rgb[0]) << 16 |
                                  std::uint32_t(rgb[1]) << 8 | rgb[2];
        for (int x = 0; x < width; ++x) {
            const auto index = y < road_top ? 32 : road[(y - road_top) * width + x];
            screen[y * width + x] = 0xff000000u | (index == 32 ? sky : palette[index]);
        }
    }
    xtr_chunky_draw_hud(screen.data(), art.data() + screen_height * 3, hud, 1, {0, 0, width, screen_height});
}
}
