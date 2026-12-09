#pragma once

#include "chunky.hpp"
#include "frontend_driver.hpp"
#include "menu_art.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace xtr {
template <typename Bytes>
void load_exact_file(const std::filesystem::path& path, Bytes& bytes) {
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
        file.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("Missing or invalid FrontEnd file: " + path.string());
}

inline DriverArt::DriverArt(const std::filesystem::path& directory) {
    load_exact_file(directory / "driver_portrait.idx", portrait_);
    load_exact_file(directory / "driver_vehicle.idx", vehicle_);
    load_exact_file(directory / "driver_name.idx", name_);
    load_exact_file(directory / "driver_markers.idx", markers_);
    load_exact_file(directory / "driver_inactive.idx", inactive_);
    load_exact_file(directory / "driver_confirmed.idx", confirmed_);
}

class FrontendArt {
    static_assert(width == XTR_MENU_WIDTH && screen_height == XTR_MENU_HEIGHT);
    template <std::size_t N> using Indices = std::array<std::uint8_t, N>;
    static void load_palette(const std::filesystem::path& path, Palette& palette) {
        Indices<256 * 3> rgb;
        load_exact_file(path, rgb);
        for (std::size_t i = 0; i < palette.size(); ++i)
            palette[i] = 0xff000000u | std::uint32_t(rgb[i * 3]) << 16 |
                         std::uint32_t(rgb[i * 3 + 1]) << 8 | rgb[i * 3 + 2];
    }

    struct Background {
        Indices<width * screen_height> pixels;
        Palette palette;

        void load(const std::filesystem::path& directory, const std::string& stem) {
            load_exact_file(directory / (stem + ".idx"), pixels);
            load_palette(directory / (stem + ".rgb"), palette);
        }
    };

public:
    enum class Scene { Title, Menu, Driver, TrackPicker, TrackPreview, RaceResults, GameOver, LapRecord,
                       CupAward, SeasonGarage, Bonus };

    explicit FrontendArt(const std::filesystem::path& directory)
        : directory_(directory), driver_art_(directory) {
        title_.load(directory, "title");
        menu_.load(directory, "menu");
        driver_.load(directory, "driver");
        preview_.load(directory, "track_loading");
        load_exact_file(directory / "preview_box.idx", preview_box_);
        load_exact_file(directory / "font.idx", font_);
        load_exact_file(directory / "buttons.idx", buttons_);
        load_exact_file(directory / "small_buttons.idx", small_buttons_);
    }

    void background(Scene scene) noexcept {
        scene_ = scene;
        overlay_ = {};
        has_world_ = false;
        has_layout_ = false;
        last_layout_ready_ = false;
        last_layout_.clear();
        clear_control_icon();
    }

    Scene scene() const noexcept { return scene_; }

    bool preview_world(const std::string& asset) {
        return has_world_ = load_panel(asset, "Worlds", "worlds", preview_world_);
    }

    bool preview_layout(const std::string& asset) {
        // The picker can ask every field while Help is held. No new file
        // operation is needed until the requested course or screen changes.
        if (asset != last_layout_) {
            last_layout_ = asset;
            last_layout_ready_ = load_panel(asset, "Layouts", "layouts", preview_layout_);
            // A name redraw or a missing replacement does not erase the map.
            has_layout_ |= last_layout_ready_;
        }
        return last_layout_ready_;
    }

    void clear_text() noexcept { xtr_menu_clear_text(&overlay_); }

    void control_icon(unsigned image) {
        if (image >= 4) throw std::runtime_error("Invalid original controller diagram");
        if (!controls_loaded_) {
            load_exact_file(directory_ / "controls.idx", controls_);
            controls_loaded_ = true;
        }
        controls_icon_ = image + 1;
    }

    void clear_control_icon() noexcept { controls_icon_ = 0; }

    void sponsor() {
        load_exact_file(directory_ / "silltunna.idx", sponsor_);
        scene_ = Scene::RaceResults;
    }

    void game_over() {
        load_exact_file(directory_ / "game_over.idx", game_over_);
        load_palette(directory_ / "game_over.rgb", game_over_palette_);
        scene_ = Scene::GameOver;
    }

    void lap_record() {
        load_exact_file(directory_ / "lap_record.idx", lap_record_);
        scene_ = Scene::LapRecord;
    }

    void cup_award() {
        if (!award_loaded_) {
            award_.load(directory_, "cup_award");
            load_exact_file(directory_ / "cup_positions.idx", cup_positions_);
            award_loaded_ = true;
        }
        place_ = 0;
        background(Scene::CupAward);
    }

    void bonus() {
        if (!bonus_loaded_) {
            bonus_.load(directory_, "bonus");
            bonus_loaded_ = true;
        }
        background(Scene::Bonus);
    }

    void award_place(unsigned index) {
        if (scene_ != Scene::CupAward || index >= 3)
            throw std::runtime_error("Invalid original cup finish position");
        place_ = index + 1;
    }

    unsigned cup_place() const noexcept { return scene_ == Scene::CupAward ? place_ : 0; }

    void season_driver(unsigned driver) {
        if (driver >= 8) throw std::runtime_error("Invalid original Season garage driver");
        season_driver_ = driver;
        scene_ = Scene::SeasonGarage;
    }

    bool glyph(unsigned character, unsigned col, unsigned row, unsigned style) noexcept {
        return xtr_menu_put_glyph(&overlay_, character, col, row, style);
    }

    bool buttons(unsigned selected, unsigned mode) noexcept {
        return xtr_menu_select_button(&overlay_, selected, mode);
    }

    void compose(Screen& screen, const XtrDriverGrid& grid) const noexcept {
        const auto& backdrop = scene_ == Scene::Title ? title_ : scene_ == Scene::Driver ? driver_ :
                               scene_ == Scene::TrackPreview ? preview_ : scene_ == Scene::CupAward ? award_ :
                               scene_ == Scene::Bonus ? bonus_ : menu_;
        const auto& palette = scene_ == Scene::GameOver ? game_over_palette_ : backdrop.palette;
        auto indices = backdrop.pixels;
        if (scene_ == Scene::Driver) driver_art_.draw(indices, grid);
        if (scene_ == Scene::TrackPicker || scene_ == Scene::TrackPreview || scene_ == Scene::RaceResults ||
            scene_ == Scene::SeasonGarage) {
            stamp<224, 35>(indices, 48, 6, preview_box_.data());
            if (scene_ == Scene::TrackPreview && has_world_) stamp<160, 100>(indices, 80, 64, preview_world_.data());
        }
        if (scene_ == Scene::SeasonGarage) driver_art_.draw_season_driver(indices, season_driver_);
        if (scene_ == Scene::RaceResults)
            for (unsigned y = 0; y < 65; ++y)
                std::copy_n(sponsor_.data() + y * 80, 80, indices.data() + (189 + y) * width + 224);
        if (scene_ == Scene::GameOver)
            for (unsigned y = 0; y < 95; ++y)
                std::copy_n(game_over_.data() + y * 192, 192, indices.data() + (80 + y) * width + 64);
        if (scene_ == Scene::LapRecord)
            for (unsigned y = 0; y < 133; ++y)
                std::copy_n(lap_record_.data() + y * 192, 192, indices.data() + (61 + y) * width + 64);
        if (const auto place = cup_place())
            stamp<128, 68>(indices, 96, 72, cup_positions_.data() + (place - 1) * 128 * 68);
        if (controls_icon_)
            for (unsigned y = 0; y < 24; ++y)
                std::copy_n(controls_.data() + ((controls_icon_ - 1) * 24 + y) * 32, 32,
                            indices.data() + (72 + y) * width + 256);
        for (std::size_t i = 0; i < screen.size(); ++i)
            screen[i] = palette[indices[i]];
        if (has_layout_ && (scene_ == Scene::TrackPreview || scene_ == Scene::TrackPicker)) {
            for (unsigned y = 0; y < 160; ++y)
                for (unsigned x = 0; x < 160; ++x)
                    screen[(y + 60) * width + x + 80] = preview_.palette[preview_layout_[y * 160 + x]];
        }
        if (scene_ == Scene::Menu)
            xtr_menu_draw_buttons(&overlay_, screen.data(), buttons_.data(), small_buttons_.data(), backdrop.palette.data());
        xtr_menu_draw_text(&overlay_, screen.data(), font_.data(), palette.data());
    }

private:
    template <typename Panel>
    bool load_panel(const std::string& asset, const char* original, const char* staged, Panel& panel) {
        const std::filesystem::path path(asset);
        if (path.parent_path() != original || path.filename().empty()) return false;
        auto name = path.filename().string();
        // The bundled archive's Layouts/Toxic_Refinery_3*.raw uses this Windows alias.
        if (name == "Toxic_Refinery_3*.raw") name = "Toxic_Refinery_3_.raw";
        const auto folder = directory_ / staged;
        auto image = folder / (name + ".idx");
        if (!std::filesystem::is_regular_file(image)) {
            const auto fold = [](std::string entry) {
                for (auto& c : entry) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                return entry;
            };
            if (!std::filesystem::is_directory(folder)) return false;
            const auto wanted = fold(image.filename().string());
            for (const auto& file : std::filesystem::directory_iterator(folder)) {
                if (file.is_regular_file() && fold(file.path().filename().string()) == wanted) {
                    image = file.path();
                    break;
                }
            }
            if (!std::filesystem::is_regular_file(image)) return false;
        }
        load_exact_file(image, panel);
        return true;
    }

    std::filesystem::path directory_;
    DriverArt driver_art_;
    Background title_, menu_, driver_, preview_, award_, bonus_;
    Indices<224 * 35> preview_box_;
    Indices<160 * 100> preview_world_;
    Indices<160 * 160> preview_layout_;
    Indices<80 * 65> sponsor_;
    Indices<192 * 95> game_over_;
    Palette game_over_palette_;
    Indices<192 * 133> lap_record_;
    Indices<3 * 128 * 68> cup_positions_;
    bool has_world_ = false;
    bool has_layout_ = false;
    bool last_layout_ready_ = false;
    std::string last_layout_;
    bool award_loaded_ = false;
    bool bonus_loaded_ = false;
    unsigned place_ = 0;
    unsigned season_driver_ = 0;
    Indices<XTR_MENU_FONT_BYTES> font_;
    Indices<XTR_MENU_BUTTON_ART_BYTES> buttons_;
    Indices<XTR_MENU_SMALL_BUTTON_ART_BYTES> small_buttons_;
    Indices<4 * 32 * 24> controls_;
    bool controls_loaded_ = false;
    unsigned controls_icon_ = 0;
    XtrMenuOverlay overlay_{};
    Scene scene_ = Scene::Title;
};
}
