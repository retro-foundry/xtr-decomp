#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace xtr {
inline constexpr int width = 320;
inline constexpr int road_height = 209;
inline constexpr int screen_height = 256;
inline constexpr int road_top = screen_height - road_height;

using IndexedRoad = std::array<std::uint8_t, width * road_height>;
using Palette = std::array<std::uint32_t, 256>;
using Screen = std::array<std::uint32_t, width * screen_height>;
inline constexpr std::size_t hud_art_size = 16 * 6 + 12 * 8 * 8 + 8 * 32 * 16 + 10 * 16 * 16;
inline constexpr std::size_t overlay_size = screen_height * 3 + hud_art_size;
using HudArt = std::span<const std::uint8_t, hud_art_size>;
using OverlayArt = std::span<const std::uint8_t, overlay_size>;

struct Hud {
    int elapsed;
    int best;
    unsigned rank;
    unsigned lap;
};

// XTR writes neighbouring groups of eight to alternating byte lanes.
// Read them in display order directly. This is a byte permutation, not C2P.
inline void read_index_pixels(std::span<std::uint8_t> frame, std::span<const std::uint8_t> source) {
    for (std::size_t start = 0; start < source.size(); start += 16)
        for (std::size_t i = 0; i < 8; ++i) {
            frame[start + i] = source[start + 2 * i];
            frame[start + 8 + i] = source[start + 2 * i + 1];
        }
}

inline IndexedRoad read_road(std::span<const std::uint8_t, width * road_height> source) {
    IndexedRoad frame{};
    read_index_pixels(frame, source);
    return frame;
}

inline void compose_hud(Screen& screen, HudArt art, Hud hud, int lap_times = 1,
                        int top = 0, int height = screen_height, int left = 0, int right = width) {
    constexpr std::array<std::uint32_t, 4> text_colours{0, 0, 0xffaa00, 0xf9f9f9};
    constexpr std::array<std::uint32_t, 4> best_colours{0, 0, 0xffaa00, 0xffaa00};
    constexpr auto lap_colours = [] {
        std::array<std::uint32_t, 16> colours{};
        colours[6] = 0xffaa00;
        colours[11] = 0xffff00;
        return colours;
    }();
    const auto stamp = [&](const std::uint8_t* glyph, int x, int y, int w, int h,
                           std::span<const std::uint32_t> colours) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) {
                const auto index = glyph[j * w + i];
                if (index && index < colours.size() && y + j >= top && y + j < top + height)
                    screen[(y + j) * width + x + i] = 0xff000000u | colours[index];
            }
    };
    const auto* label = art.data();
    const auto* digits = label + 16 * 6;
    const auto* ranks = digits + 12 * 8 * 8;
    const auto* laps = ranks + 8 * 32 * 16;
    const auto timer = [&](int centiseconds, int y, const auto& colours) {
        std::array<int, 8> chars{11, 11, 10, 11, 11, 10, 11, 11};
        if (centiseconds >= 0) {
            const int cs = centiseconds % 100;
            const int ss = centiseconds / 100 % 60;
            const int mm = centiseconds / 6000 % 100;
            chars = {mm / 10, mm % 10, 10, ss / 10, ss % 10, 10, cs / 10, cs % 10};
        }
        for (int i = 0; i < 8; ++i)
            stamp(digits + chars[i] * 64, right - 64 + i * 8, y, 8, 8, colours);
    };
    if (lap_times >= 0) timer(hud.elapsed, top + 1, text_colours);
    if (lap_times > 0) timer(hud.best, top + 10, best_colours);
    if (hud.lap) {
        stamp(label, left + 8, top + height - 25, 16, 6, text_colours);
        if (hud.lap < 10) stamp(laps + hud.lap * 256, left + 8, top + height - 18, 16, 16, lap_colours);
    }
    if (hud.rank >= 1 && hud.rank <= 8)
        stamp(ranks + (hud.rank - 1) * 512, right - 32, top + height - 18, 32, 16, text_colours);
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
    compose_hud(screen, art.subspan<screen_height * 3>(), hud);
}
}
