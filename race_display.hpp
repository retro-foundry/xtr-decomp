#pragma once

#include "frontend_art.hpp"
#include "race_pause.hpp"
#include "race_pause.h"
#include "race_view.hpp"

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
        if (race_view_count(ram) > 1) {
            compose_split(screen, pixels, palette, ram);
            return;
        }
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
                    arena ? -1 : static_cast<std::int16_t>(ram.peek16(pause::lap_times)));
        if (arena) draw_arena_scores(screen, ram, player, 0, screen_height, width);
        if (phase <= -2 && static_cast<std::int16_t>(ram.peek16(player + 0xb2)) >= 0)
            draw_item(screen, palette, ram, player);
        if (ram.peek16(0x8e151c) == 1) draw_options(screen, ram);
    }

private:
    enum { item_types = 20, item_width = 16, item_height = 15 };

    void compose_split(Screen& screen, std::span<const std::uint8_t> pixels, const Palette& palette,
                       const arecomp::GuestMemory& ram) const {
        if (pixels.size() != screen.size())
            throw arecomp::FatalError{"invalid XTR split-screen frame", race_publish};
        const auto layout = split_view_layout(ram);
        const auto sky = ram.peek32(0x900f2c), ground = ram.peek32(0x900f30);
        const auto sky_rows = std::max(0, int(layout.rows) - int(ram.peek16(0x8e14da)));
        const auto y_horizon = int(layout.panel_height) * sky_rows / int(layout.rows);
        const auto phase = static_cast<std::int16_t>(ram.peek16(0x90ecc4));
        const auto lights = ram.peek16(0x90d8c2);
        const bool arena = (ram.peek16(pause::race_type) & 0x8000u) != 0;
        const auto local = ram.peek16(0x8e141c);
        const auto first_car = ram.peek16(0x8e1416) ? ram.peek16(0x8e1418) : 0;
        screen.fill(0xff000000);
        for (unsigned i = 0; i < layout.count; ++i) {
            const auto top = layout.top + i * layout.panel_height;
            for (unsigned y = 0; y < layout.panel_height; ++y) {
                const auto distance = int(y) - y_horizon;
                const auto gradient = distance >= 0 && ground ? ram.peek32(ground + std::min(distance, 255) * 4) :
                                      sky ? ram.peek32(sky + std::clamp(-distance - 1, 0, 255) * 4) : palette[32];
                const auto start = (top + y) * width + layout.left;
                for (unsigned x = 0; x < layout.panel_width; ++x) {
                    const auto index = pixels[start + x];
                    screen[start + x] = 0xff000000u | (index == 32 ? gradient & 0xffffffu : palette[index]);
                }
            }
            if (phase >= -1 && phase <= 4 && lights < 5 && layout.panel_width >= 64) {
                const auto left = layout.left + (layout.panel_width - 64) / 2;
                const auto y_start = layout.panel_height / 4;
                const auto* light = lights_.data() + lights * 64 * 32;
                for (unsigned y = 0; y < 32 && y + y_start < layout.panel_height; ++y)
                    for (unsigned x = 0; x < 64; ++x)
                        if (const auto colour = light[y * 64 + x])
                            screen[(top + y_start + y) * width + left + x] = 0xff000000 | light_palette_[colour];
            }
            if (i >= local) continue; // The extra camera has no driver status.
            const auto car = 0x8e16dau + (first_car + i) * 0xe2;
            compose_hud(screen, hud_, {static_cast<std::int16_t>(ram.peek16(car + 0x9a)),
                                      static_cast<std::int16_t>(ram.peek16(car + 0x9c)),
                                      ram.peek16(car + 0xaa), ram.peek16(car + 0xa2)},
                        arena ? -1 : static_cast<std::int16_t>(ram.peek16(pause::lap_times)),
                        top, layout.panel_height, layout.left, layout.left + layout.panel_width);
            if (arena) draw_arena_scores(screen, ram, car, top, layout.panel_height, layout.left + layout.panel_width);
            if (phase <= -2 && static_cast<std::int16_t>(ram.peek16(car + 0xb2)) >= 0)
                draw_item(screen, palette, ram, car, layout.left, top, layout.panel_height);
        }
        if (ram.peek16(0x8e151c) == 1) draw_options(screen, ram);
    }

    void draw_arena_scores(Screen& screen, const arecomp::GuestMemory& ram, arecomp::u32 car,
                           int top, int height, int right) const {
        const auto mode = static_cast<std::int16_t>(ram.peek16(pause::lap_times));
        if (mode < 0) return;
        const auto* digits = hud_.data() + 16 * 6;
        const auto stamp = [&](unsigned glyph, int x, int y, bool alternate) {
            const auto* pixels = digits + glyph * 64u;
            for (int j = 0; j < 8 && y + j < top + height; ++j)
                for (int i = 0; i < 8; ++i) {
                    const auto c = pixels[j * 8 + i];
                    if (c >= 2 && x + i >= 0 && x + i < right)
                        screen[(y + j) * width + x + i] = alternate || c == 2 ? 0xffffaa00u : 0xfff9f9f9u;
                }
        };
        const auto total = static_cast<std::int16_t>(ram.peek16(car + 0xe0));
        const auto magnitude = static_cast<unsigned>(total < 0 ? -total : total);
        if (total < 0) stamp(11, right - 32, top + 1, true);
        stamp(magnitude / 100 % 10, right - 24, top + 1, total < 0);
        stamp(magnitude / 10 % 10, right - 16, top + 1, total < 0);
        stamp(magnitude % 10, right - 8, top + 1, total < 0);
        const auto count = ram.peek16(0x8e1422);
        if (!mode || !count || count > 8) return;
        const auto seat = ram.peek16(car + 0x32);
        const auto layout = 0x90fa20u + (count - 1u) * 32u;
        // The authored score grid encodes a scanline and an eight-pixel
        // glyph column. Resolve those cells directly into the SDL viewport.
        for (unsigned i = 0; i < count; ++i) {
            const auto cell = static_cast<std::int16_t>(ram.peek16(layout + 2 * i));
            if (cell < 0) continue;
            const bool alternate = ram.peek16(layout + 16 + 2 * i) != 0;
            const auto score = ram.peek8(car + 0xd0 + i);
            const auto x = right - (4 - (cell & 15)) * 8;
            const auto y = top + cell / 16;
            const bool empty = i == seat || (score & 0x80u);
            stamp(empty ? 11 : score % 10, x, y, alternate);
            stamp(empty ? 11 : score / 10, x - 8, y, alternate);
        }
    }

    void draw_item(Screen& screen, const Palette& palette, const arecomp::GuestMemory& ram,
                   arecomp::u32 player, int left = 0, int top = 0, int height = screen_height) const noexcept {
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
        for (int y = 0; y < item_height && y + 1 < height; ++y)
            for (int x = 0; x < item_width; ++x)
                if (const auto colour = icon[y * item_width + x])
                    screen[(top + y + 1) * width + left + 8 + x] = 0xff000000u | palette[colour];
    }

    static void draw_options(Screen& screen, const arecomp::GuestMemory& ram) {
        constexpr int left = 96, top = 104;
        constexpr auto dark = 0xff0f0000u, light = 0xfff0fdf0u, selected = 0xfff0a200u;
        for (int y = 0; y <= 48; ++y) {
            for (int x = 0; x < 128; ++x) {
                if ((y == 0 && x == 127) || (y == 48 && x == 0)) continue;
                const bool border = y && x && (y >= 47 || y <= 2 || x <= 2 || x >= 126);
                screen[(top + y) * width + left + x] = border ? light : dark;
            }
        }
        const int selection = ram.peek16(pause::row);
        std::uint8_t cells[XTR_PAUSE_ROWS][XTR_PAUSE_COLUMNS];
        const auto read = [](const void* memory, arecomp::u32 addr) {
            return static_cast<const arecomp::GuestMemory*>(memory)->peek8(addr);
        };
        xtr_pause_display_cells({ram.peek32(pause::text), ram.peek16(pause::page), ram.peek16(0x8e14a8),
                                 ram.peek16(0x8e14b4), ram.peek16(0x8e143a), ram.peek16(0x8dfa70),
                                 ram.peek16(pause::lap_times), ram.peek16(pause::race_type)}, read, &ram, cells);
        for (int row = 0; row < XTR_PAUSE_ROWS; ++row) {
            for (int column = 0; column < XTR_PAUSE_COLUMNS; ++column) {
                const int ch = cells[row][column];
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
