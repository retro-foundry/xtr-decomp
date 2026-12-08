#pragma once

#include "chunky.hpp"

#include <array>
#include <cstdint>
#include <filesystem>

namespace xtr {
using IndexedScreen = std::array<std::uint8_t, width * screen_height>;

enum class Blend { Copy, Mask, Or };

template <int W, int H, Blend Mode = Blend::Copy>
void stamp(IndexedScreen& dest, int x, int y, const std::uint8_t* source,
           const std::uint8_t* mask = nullptr) noexcept {
    for (int row = 0; row < H; ++row)
        for (int col = 0; col < W; ++col) {
            const auto i = row * W + col;
            auto& dst = dest[(y + row) * width + x + col];
            if constexpr (Mode == Blend::Mask) dst = (dst & ~mask[i]) | (source[i] & mask[i]);
            else if constexpr (Mode == Blend::Or) dst |= source[i];
            else dst = source[i];
        }
}

struct DriverGrid {
    struct Player { unsigned driver{}; bool confirmed{}; };
    std::array<Player, 4> players{};
    unsigned count{};
};

class DriverArt {
public:
    explicit DriverArt(const std::filesystem::path& directory);

    void draw_season_driver(IndexedScreen& indices, unsigned driver) const noexcept {
        masked<48, 52>(indices, 8, 56, portrait_, driver);
        masked<80, 16>(indices, 74, 54, name_, driver);
        masked<80, 64>(indices, 68, 83, vehicle_, driver);
    }

    void draw(IndexedScreen& indices, const DriverGrid& grid) const noexcept {
        for (unsigned i = 0; i < 4; ++i) {
            const int left = (i & 1) * 160, top = (i >> 1) * 111;
            if (i >= grid.count) {
                stamp<160, 111>(indices, left, top, inactive_.data());
                continue;
            }
            const auto [driver, confirmed] = grid.players[i];
            masked<48, 52>(indices, left + 8, top + 8, portrait_, driver);
            masked<80, 16>(indices, left + 74, top + 6, name_, driver);
            masked<80, 64>(indices, left + 68, top + 35, vehicle_, driver);
            if (confirmed) stamp<160, 111, Blend::Or>(indices, left, top, confirmed_.data());
            const auto* marker = markers_.data() + i * 32 * 26;
            for (unsigned y = 0; y < 26; ++y)
                for (unsigned x = 0; x < 32; ++x)
                    if (const auto index = marker[y * 32 + x])
                        indices[(223 + y) * width + 83 + driver * 28 + x] = 240 + index;
        }
    }

private:
    template <int W, int H, std::size_t N>
    static void masked(IndexedScreen& pixels, int x, int y,
                       const std::array<std::uint8_t, N>& art, unsigned driver) noexcept {
        static_assert(N == 9 * W * H);
        stamp<W, H, Blend::Mask>(pixels, x, y, art.data() + driver * W * H, art.data() + 8 * W * H);
    }

    std::array<std::uint8_t, 9 * 48 * 52> portrait_;
    std::array<std::uint8_t, 9 * 80 * 64> vehicle_;
    std::array<std::uint8_t, 9 * 80 * 16> name_;
    std::array<std::uint8_t, 4 * 32 * 26> markers_;
    std::array<std::uint8_t, 160 * 111> inactive_, confirmed_;
};
}
