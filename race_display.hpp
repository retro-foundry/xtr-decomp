#pragma once

#include "frontend_art.hpp"
#include "race_pause.hpp"
#include "race_view.hpp"

#include <string_view>

namespace xtr {
// Direct RGB rendering uses the track's live CMAP, horizon and optional
// ground ramp. Overlay pixels are staged independently from the Race member.
class LiveRaceDisplay {
public:
    explicit LiveRaceDisplay(const std::filesystem::path& art) {
        load_exact_file(art / "race-hud.idx", hud_);
        load_exact_file(art / "race-countdown.idx", lights_);
        load_exact_file(art / "race-items.idx", items_);
        std::array<std::uint8_t, 48> rgb;
        load_exact_file(art / "race-countdown.rgb", rgb);
        for (std::size_t i = 0; i < light_palette_.size(); ++i)
            light_palette_[i] = rgb[i * 3] << 16 | rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
    }

    static void start_palette(const arecomp::GuestMemory& ram, Palette& palette) {
        const auto descriptor = ram.peek32(0x8e1fa2);
        const auto colours = ram.peek32(descriptor + 120);
        if (!descriptor || !colours)
            throw arecomp::FatalError{"XTR race display has no track palette", descriptor};
        for (unsigned i = 0; i < 256; ++i)
            palette[i] = ram.peek32(colours + i * 4) & 0xffffff;
    }

    void compose(Screen& screen, std::span<const std::uint8_t> pixels, const Palette& palette,
                 const arecomp::GuestMemory& ram) const {
        using arecomp::u32;
        const auto sky = ram.peek32(0x900f2c), ground = ram.peek32(0x900f30);
        const int height = ram.peek16(0x8e142a);
        const int sky_rows = (height - ram.peek16(0x8e14da)) * (ram.peek16(0x8e1432) ? 1 : 2);
        const int top = screen_height - static_cast<int>(pixels.size() / width);
        for (int y = 0; y < screen_height; ++y) {
            const int sky_index = std::clamp(sky_rows - 1 - y, 0, 255);
            const int ground_index = std::clamp(y - sky_rows, 0, 255);
            const u32 gradient = y >= sky_rows && ground ? ram.peek32(ground + ground_index * 4) :
                                 sky ? ram.peek32(sky + sky_index * 4) : palette[32];
            for (int x = 0; x < width; ++x) {
                const auto index = y < top ? 32 : pixels[(y - top) * width + x];
                screen[y * width + x] = 0xff000000 | (index == 32 ? (gradient & 0xffffff) : palette[index]);
            }
        }
        const auto phase = static_cast<std::int16_t>(ram.peek16(0x90ecc4));
        const auto lights = ram.peek16(0x90d8c2);
        if (phase >= -1 && phase <= 4 && lights < 5) {
            const int left = (int(ram.peek8(0x91b722)) - 0x40) * 2;
            const auto* light = lights_.data() + lights * 64 * 32;
            for (int y = 0; y < 32; ++y)
                for (int x = std::max(0, -left); x < std::min(64, width - left); ++x)
                    if (auto colour = light[y * 64 + x])
                        screen[(64 + y) * width + left + x] = 0xff000000 | light_palette_[colour];
        }
        constexpr u32 player = 0x8e16da;
        const bool arena = (ram.peek16(pause::race_type) & 0x8000u) != 0;
        compose_hud(screen, hud_, {static_cast<std::int16_t>(ram.peek16(player + 0x9a)),
                                  static_cast<std::int16_t>(ram.peek16(player + 0x9c)),
                                  ram.peek16(player + 0xaa), ram.peek16(player + 0xa2)},
                    arena ? 1 : static_cast<std::int16_t>(ram.peek16(pause::lap_times)));
        if (phase <= -2 && static_cast<std::int16_t>(ram.peek16(player + 0xb2)) >= 0)
            draw_item(screen, palette, ram, player);
        if (ram.peek16(0x8e151c) == 1) draw_options(screen, ram);
    }

private:
    enum { item_types = 20, item_width = 16, item_height = 15 };

    void draw_item(Screen& screen, const Palette& palette, const arecomp::GuestMemory& ram,
                   arecomp::u32 player) const noexcept {
        // Ship the flat atlas, not the original attached-sprite compositor.
        // The held-item word also changes during the original pickup roulette.
        const int item = static_cast<std::int16_t>(ram.peek16(player + 0x2c));
        if (!item || item < -item_types || item > item_types) return;
        // Negative IDs select the activated bank and flash at the original phase.
        if (item < 0 && ((ram.peek8(0x8e14b9) & 2u) ||
                         (item == -5 && ram.peek16(player + 0x20) == 21)))
            return;
        const auto index = item < 0 ? item_types - item - 1 : item - 1;
        const auto* icon = items_.data() + index * item_width * item_height;
        for (int y = 0; y < item_height; ++y)
            for (int x = 0; x < item_width; ++x)
                if (const auto colour = icon[y * item_width + x])
                    screen[(y + 1) * width + 8 + x] = 0xff000000u | palette[colour];
    }

    static void draw_options(Screen& screen, const arecomp::GuestMemory& ram) {
        constexpr int left = 96, top = 104, columns = 32, rows = 8;
        constexpr auto dark = 0xff0f0000u, light = 0xfff0fdf0u, selected = 0xfff0a200u;
        for (int y = 0; y <= 48; ++y) {
            for (int x = 0; x < 128; ++x) {
                if ((y == 0 && x == 127) || (y == 48 && x == 0)) continue;
                const bool border = y && x && (y >= 47 || y <= 2 || x <= 2 || x >= 126);
                screen[(top + y) * width + left + x] = border ? light : dark;
            }
        }
        const auto text = ram.peek32(pause::text);
        const int selection = ram.peek16(pause::row);
        if (!text) return;
        const auto page = ram.peek16(pause::page);
        const auto mode = [&](arecomp::u32 address) {
            return std::clamp(int(static_cast<std::int16_t>(ram.peek16(address))), -1, 1);
        };
        for (int row = 0; row < rows; ++row) {
            // Use the original option text tables without the Amiga sprite redraw.
            auto line = text + row * columns;
            std::string_view replacement;
            if (page == 1 && row == 6) replacement = "       SCREEN MODE : SDL3";
            if (page == 2 && row >= 3 && row <= 6) {
                constexpr std::string_view lines[]{"     INTEGER PIXEL SCALING",
                                                   "     RESIZE THE SDL WINDOW", " ", " "};
                replacement = lines[row - 3];
            }
            if (page == 3) {
                switch (row) {
                case 3: line = 0x91d814 + (mode(0x8e143a) < 0 ? 32 : 0); break;
                case 4: line = 0x91d8b4 + 32 * mode(0x8dfa70); break;
                case 5:
                    if (ram.peek16(pause::race_type) & 0x8000u)
                        replacement = "     KILL DISPLAY UNAVAILABLE";
                    else
                        line = 0x91d914 + 32 * mode(pause::lap_times);
                    break;
                case 6: replacement = "      DITHERING: AMIGA ONLY"; break;
                }
            }
            if (page == 4 && row >= 3 && row <= 6)
                replacement = row == 3 ? "   SECOND CAMERA UNAVAILABLE" : " ";
            for (int column = 0; column < columns; ++column) {
                int ch = replacement.empty() ? ram.peek8(line + column) :
                    (column < static_cast<int>(replacement.size()) ? replacement[column] : ' ');
                if (page == 1 && row == 5) {
                    if (column == 19 || column == 20) {
                        const unsigned fps = std::min<unsigned>(ram.peek16(0x8e14a8), 99);
                        ch = '0' + (column == 19 ? fps / 10 : fps % 10);
                    } else if (column == 25 || column == 26) {
                        const auto cap = std::clamp<unsigned>(ram.peek16(0x8e14b4), 1, 5);
                        ch = ram.peek8(0x91d808 + 2 * cap + column - 25);
                    }
                }
                if (!ch) return;
                if (ch < 32 || ch >= 106) continue;
                for (int y = 0; y < 6; ++y) {
                    const auto glyph = ram.peek8(0x8e59f0 + y * 74 + ch - 32);
                    for (int x = 0; x < 4; ++x)
                        if (glyph & (0x80 >> x))
                            screen[(top + row * 6 + y) * width + left + column * 4 + x] =
                                row == selection ? selected : light;
                }
            }
        }
    }

    std::array<std::uint8_t, hud_art_size> hud_;
    std::array<std::uint8_t, 5 * 32 * 64> lights_;
    std::array<std::uint8_t, 2 * item_types * item_width * item_height> items_;
    std::array<std::uint32_t, 16> light_palette_;
};
}
