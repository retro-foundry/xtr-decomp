#include "native_callback.hpp"
#include "game_runtime.h"
#include "frame_memory.h"
#include "lap_record.h"
#include "race_pause.h"
#include "race_ai.h"
#include "race_backdrop.h"
#include "race_projection.h"
#include "race_setup.h"
#include "race_heap.h"
#include "race_lifecycle.h"
#include "race_object_motion.h"
#include "race_palette.h"
#include "race_effects.h"
#include "race_hud.h"
#include "race_sfx.h"
#include "race_surface.h"
#include "course_service.h"
#include "season_flow.h"
#include "race_view.hpp"
#include "sdl_view.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace xtr::abi;
namespace fs = std::filesystem;

std::string path_utf8(const fs::path& path) {
    const auto bytes = path.generic_u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

using PcmField = std::array<std::int16_t, XTR_RACE_PCM_SAMPLES>;

struct ReplayImage {
    unsigned width = xtr::width;
    unsigned height = xtr::screen_height;
    unsigned pitch = xtr::width;
    size_t capacity = 0;
    std::unique_ptr<u32, decltype(&xtr_frame_free)> pixels{nullptr, xtr_frame_free};

    void size(unsigned w, unsigned h) {
        width = w;
        height = h;
        pitch = static_cast<unsigned>(xtr_cache_pitch(w * sizeof(u32)) / sizeof(u32));
        const auto needed = static_cast<size_t>(pitch) * height;
        if (needed > capacity) {
            auto* next = static_cast<u32*>(xtr_frame_alloc(needed * sizeof(u32)));
            if (!next) throw std::bad_alloc{};
            pixels.reset(next);
            capacity = needed;
        }
    }
    std::span<const u32> row(unsigned y) const { return {pixels.get() + static_cast<size_t>(y) * pitch, width}; }
};

class Frontend {
public:
    Frontend(const fs::path& program_path, const fs::path& assets, const fs::path& art,
             const fs::path& save_dir) {
        const auto asset_path = fs::canonical(assets);
        const auto program = path_utf8(program_path);
        const auto race = path_utf8(program_path.parent_path() / "Race.xtrp");
        const auto root = path_utf8(asset_path);
        const auto packed = path_utf8(asset_path.parent_path() / "packed");
        const auto art_path = path_utf8(art);
        const auto save = path_utf8(save_dir);
        const XtrGamePaths paths{program.c_str(), race.c_str(), root.c_str(), packed.c_str(),
                                 art_path.c_str(), save.c_str()};
        unsigned trace = 0;
        if (std::getenv("XTR_TEST_COLLISION_TRACE") || std::getenv("XTR_TEST_WALL_TRACE"))
            trace |= XTR_GAME_TRACE_CONTACTS;
        if (std::getenv("XTR_TEST_AI_TRACE")) trace |= XTR_GAME_TRACE_AI;
        if (std::getenv("XTR_TEST_RENDER_TRACE")) trace |= XTR_GAME_TRACE_RENDER;
        if (std::getenv("XTR_TEST_STANDINGS_TRACE")) trace |= XTR_GAME_TRACE_STANDINGS;
        trace_items_ = std::getenv("XTR_TEST_ITEMS") != nullptr;
        trace_season_ = std::getenv("XTR_TEST_SEASON_TRACE") != nullptr;
        trace_course_ = std::getenv("XTR_TEST_COURSE_TRACE") != nullptr;
        XtrGameError error{};
        game_.reset(xtr_game_open(&paths, 0x585452u, trace, &error));
        if (!game_) {
            if (error.kind == XTR_GAME_NO_MEMORY) throw std::bad_alloc{};
            if (error.kind == XTR_GAME_FAULT) {
                const auto message = std::string(error.detail) + " at $" + [&] {
                    char address[9];
                    std::snprintf(address, sizeof(address), "%08x", error.address);
                    return std::string(address);
                }();
                throw std::runtime_error(message);
            }
            throw std::runtime_error(error.detail);
        }
    }

    void tick(const XtrInputFrame& input) {
        if (!xtr_game_tick(game_.get(), &input)) check_game();
    }

    void compose(ReplayImage& screen, std::optional<unsigned> fraction = {}, Uint64* raster_ns = nullptr) {
        screen.size(xtr_game_frame_width(game_.get()), xtr_game_frame_height(game_.get()));
        if (fraction) {
            const auto start = raster_ns ? SDL_GetTicksNS() : 0;
            if (!xtr_game_prepare_motion(game_.get(), *fraction)) check_game();
            if (raster_ns) *raster_ns += SDL_GetTicksNS() - start;
        }
        const bool drawn = xtr_game_compose_pitched(game_.get(), screen.pixels.get(), screen.pitch, screen.capacity);
        if (!drawn) check_game();
    }
    XtrGame* native_game() const { return game_.get(); }

    void check_game() const {
        const auto& fault = game_->error;
        switch (fault.kind) {
        case XTR_GAME_OK: break;
        case XTR_GAME_FAULT: throw FatalError{fault.detail, fault.address};
        case XTR_GAME_READ_FAULT:
        case XTR_GAME_WRITE_FAULT: throw MemoryFault{fault.address, fault.kind == XTR_GAME_READ_FAULT};
        case XTR_GAME_NO_MEMORY: throw std::bad_alloc{};
        case XTR_GAME_HOST_ERROR: throw std::runtime_error(fault.detail);
        }
    }

    u32 callback() { return read32(0x876890); }
    u32 menu() { return read32(0x876a72); }
    u16 state() { return read16(0x876894); }
    u32 pc() const noexcept { return game_->frame.pc; }
    bool race_started() const noexcept { return game_->racing; }
    bool race_paused() const { return xtr_game_paused(game_.get()); }
    unsigned race_frames() const noexcept { return game_->race_frames; }
    void report_race_probes() const {
        if (game_->trace & XTR_GAME_TRACE_CONTACTS) {
            std::printf("%u blocking wall contacts\n", game_->contact_trace.vehicle.wall_contacts);
            std::printf("%u wall rebounds, %u stops or resets\n", game_->contact_trace.vehicle.wall_rebounds, game_->contact_trace.vehicle.wall_stops);
            std::printf("%u car-to-car contact dispatches\n", game_->contact_trace.vehicle.car_contacts);
            std::printf("%u car-to-car speed transfers\n", game_->contact_trace.vehicle.car_impacts);
            std::printf("%u airborne bounces, %u reflections, %u crashes\n",
                        game_->contact_trace.vehicle.air_bounces, game_->contact_trace.vehicle.air_reflections, game_->contact_trace.vehicle.air_crashes);
            std::printf("%u close car crashes, %u contact spins\n", game_->contact_trace.vehicle.close_crashes, game_->contact_trace.vehicle.contact_spins);
            std::printf("%u prop value, %u solid, %u fade, %u spin, %u push dispatches\n",
                        game_->contact_trace.props[XTR_TRACK_VALUE], game_->contact_trace.props[XTR_TRACK_SOLID], game_->contact_trace.props[XTR_TRACK_FADE],
                        game_->contact_trace.props[XTR_TRACK_SPIN], game_->contact_trace.props[XTR_TRACK_PUSH]);
            std::printf("%u prop top glances, %u underside crashes\n", game_->contact_trace.glances, game_->contact_trace.underside_crashes);
        }
        if (game_->trace & XTR_GAME_TRACE_AI)
            std::printf("%u computer driver gate advances, %u recoveries, %u item decisions\n",
                        game_->driver_trace.gate_advances, game_->driver_trace.recoveries, game_->driver_trace.items);
        if (game_->trace & XTR_GAME_TRACE_RENDER)
            std::printf("%u backdrop clears, %u panorama draws (%u tall, %u dense), %u projected ground rows\n",
                        game_->renderer.stats.clears, game_->renderer.stats.panoramas, game_->renderer.stats.tall_panoramas,
                        game_->renderer.stats.dense_panoramas, game_->renderer.stats.ground_rows);
        if (game_->trace & XTR_GAME_TRACE_RENDER)
            std::printf("%u car, %u effect and %u trackside scene entries\n",
                        game_->renderer.stats.cars, game_->renderer.stats.effects, game_->renderer.stats.objects);
        if (game_->trace & XTR_GAME_TRACE_RENDER)
            std::printf("%u chunky sprites drawn (%u mirrored)\n", game_->renderer.stats.sprites, game_->renderer.stats.mirrored_sprites);
        if (game_->trace & XTR_GAME_TRACE_STANDINGS)
            std::printf("%u race standings updates\n", game_->progress_trace.standings);
        if (game_->trace & XTR_GAME_TRACE_STANDINGS)
            std::printf("%u forward gates, %u backward gates, %u laps, %u human finishes\n",
                        game_->progress_trace.forward_gates, game_->progress_trace.backward_gates, game_->progress_trace.laps, game_->progress_trace.human_finishes);
        if (game_->trace & XTR_GAME_TRACE_STANDINGS)
            std::printf("%u post-finish rollouts, %u primary and %u alternate result pages\n",
                        game_->progress_trace.rollouts, game_->progress_trace.primary_results, game_->progress_trace.alternate_results);
        if (game_->trace & XTR_GAME_TRACE_STANDINGS)
            std::printf("%u Cup opponent presets, %u Cup grid reversals, %u Cup podium orders\n",
                        game_->competition_trace.presets, game_->competition_trace.grid_reversals, game_->competition_trace.podium_orders);
        if (game_->trace & XTR_GAME_TRACE_STANDINGS)
            std::printf("%u result exports, %u unfinished human drivers moved to the rear\n",
                        game_->race_exports, game_->deferred_drivers);
    }
    void mix_race_audio(std::int16_t* pcm) { xtr_game_mix_effects(game_.get(), pcm); }

    PcmField mix_race_audio() {
        PcmField pcm;
        mix_race_audio(pcm.data());
        return pcm;
    }

    void mix_music(std::int16_t* pcm) { xtr_game_mix_music(game_.get(), pcm); }

    PcmField mix_music() {
        PcmField pcm;
        mix_music(pcm.data());
        return pcm;
    }

    void write_music_witness(std::ostream& out, unsigned field) {
        const auto& module = game_->racing ? game_->music : game_->front.theme.player;
        out << field << ' ' << game_->racing << ' ' << module.playing << ' '
            << static_cast<std::int16_t>(peek16(module_choice)) << ' '
            << module.muted << ' ' << module.order << ' ' << module.row << ' '
            << module.tick << ' ' << module.tempo << ' ' << (game_->racing && race_paused()) << '\n';
        if (!out) throw std::runtime_error("Could not write XTR music-state capture");
    }

    void save_setup_witness(const fs::path& path) const {
        std::ofstream out(path);
        const auto current = peek32(0x876a72);
        out << current << ' ' << (current ? peek16(current + 0x16) : 0) << ' '
            << peek16(menu_preferences + 4) << ' ' << unsigned(peek8(menu_preferences + 0x10)) << ' '
            << peek16(0x876a7e) << ' ' << static_cast<std::int16_t>(peek16(module_choice)) << ' '
            << unsigned(peek8(menu_preferences + 8)) << ' ' << unsigned(peek8(menu_preferences + 9));
        for (unsigned i = 0; i < 3; ++i) out << ' ' << unsigned(peek8(menu_preferences + 0x6a + i));
        out << '\n';
        if (!out) throw std::runtime_error("Could not write XTR setup-state capture");
    }

    void save_controller_witness(const fs::path& path) const {
        std::ofstream out(path, std::ios::binary);
        const auto menu = peek32(0x876a72);
        const auto word = [&](u32 value) {
            for (int i = 24; i >= 0; i -= 8) out.put(static_cast<char>(value >> i));
        };
        word(menu);
        word(menu ? peek16(menu + 0x16) : 0);
        for (unsigned i = 0; i < XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS; ++i)
            out.put(static_cast<char>(peek8(XTR_BOOT_INPUT_MAP + i)));
        if (!out) throw std::runtime_error("Could not write XTR controller capture");
    }

    std::string course_name() const {
        char course[XTR_GAME_COURSE_NAME_BYTES];
        xtr_game_course_name(game_.get(), course);
        return course;
    }

    void controller_probe(unsigned field) const {
        const auto course = course_name();
        constexpr u32 player = 0x8e16da;
        auto race_word = [&](u32 address) -> int {
            return game_->racing ? static_cast<std::int16_t>(peek16(address)) : 0;
        };
        auto position = [&](u32 address) -> std::int32_t {
            return game_->racing ? static_cast<std::int32_t>(peek32(address)) : 0;
        };
        const u32 record = peek32(0x878560);
        const unsigned best_record = record >= 0x878b3c && record <= 0x878b3c + 0x2600 - 38 ?
                                         peek16(record + 36) : 0;
        std::printf("{\"field\":%u,\"pc\":%u,\"race\":%u,\"frames\":%u,\"course\":\"%s\","
                    "\"track_ready\":%u,\"x\":%d,\"z\":%d,\"heading\":%d,\"lap\":%d,\"rank\":%d,"
                    "\"finished\":%d,\"countdown\":%d,\"countdown_ticks\":%d,"
                    "\"launch_mode\":%d,\"launch_latch\":%d,\"launch_timer\":%d,"
                    "\"best_lap\":%d,\"course_record\":%u,\"cup_place\":%u,\"menu_state\":%u",
                    field, game_->frame.pc, unsigned(game_->racing), game_->race_frames, course.c_str(),
                    unsigned(xtr_frontend_art_scene(game_->art) == XTR_SCENE_PREVIEW && peek32(0x87862a)),
                    position(player + 0x6c), position(player + 0x70), race_word(player + 0x8a),
                    race_word(player + 0xa2), race_word(player + 0xaa), race_word(player + 0xb2),
                    race_word(0x90ecc4), race_word(0x90ecc6), race_word(player + 4),
                    race_word(player + 6), race_word(player + 8), race_word(player + 0x9c), best_record,
                    xtr_frontend_art_cup_place(game_->art),
                    unsigned(peek16(0x876894)));
        if (trace_items_)
            std::printf(",\"item\":%d,\"item_state\":%d,\"item_timer\":%d,\"speed\":%d,\"item_effects\":%d",
                        race_word(player + 0x2c), race_word(player + 0x20),
                        race_word(player + 0x22), race_word(player + 0x64),
                        game_->racing ? race_word(0x903558) + 1 : 0);
        if (trace_season_) {
            const auto menu = peek32(0x876a72);
            std::printf(",\"menu\":%u,\"menu_row\":%u,\"competition_mode\":%u,\"engine_class\":%u,"
                        "\"cup_index\":%u,\"unrestricted\":%u",
                        menu, menu ? unsigned(peek16(menu + 0x16)) : 0u, unsigned(peek16(XTR_SEASON_SETTINGS)),
                        unsigned(peek16(XTR_SEASON_SETTINGS + 2)), unsigned(peek16(XTR_SEASON_SETTINGS + 0x64)),
                        unsigned(peek8(XTR_SEASON_SETTINGS + 0x68) != 0));
            std::printf(",\"scene\":%u,\"lap_limit\":%d,\"season_leg\":%u,\"season_cup\":%u,"
                        "\"season_round\":%u,\"final_standings\":%u,\"results_page\":%u,"
                        "\"season_points\":%u,\"season_cash\":%u,\"checkpoint\":%d,\"player_speed\":%d",
                        unsigned(xtr_frontend_art_scene(game_->art)), race_word(0x8e1522),
                        unsigned(peek16(XTR_SEASON_LEG)), unsigned(peek16(XTR_SEASON_CUP)),
                        unsigned(peek16(XTR_SEASON_ROUND)), unsigned(peek8(XTR_SEASON_FINAL_STANDINGS) != 0),
                        unsigned(game_->front.panels.result_page), unsigned(peek16(XTR_SEASON_ROSTER + 6)),
                        peek32(XTR_SEASON_ROSTER + 8), race_word(player + 0xae), race_word(player + 0x64));
        }
        if (trace_course_ && game_->racing) {
            const unsigned drivers = peek16(0x8e1422);
            const u32 surfaces = peek32(0x8e1fae);
            std::printf(",\"cars\":[");
            for (unsigned i = 0; i < drivers && i < 8; ++i) {
                const u32 car = player + i * 0xe2;
                const u32 x = peek32(car + 0x6c), z = peek32(car + 0x70);
                const unsigned material = peek8(surfaces + xtr_surface_tile_offset(x, z));
                std::printf("%s{\"x\":%d,\"z\":%d,\"heading\":%d,\"speed\":%d,\"mode\":%d,"
                            "\"ground\":%d,\"material\":%u,\"lap\":%d,\"checkpoint\":%d,\"finished\":%d,"
                            "\"node\":%d,\"target_x\":%d,\"target_z\":%d,\"confidence\":%d}",
                            i ? "," : "", position(car + 0x6c), position(car + 0x70),
                            race_word(car + 0x8a), race_word(car + 0x64), race_word(car + 4),
                            race_word(car + 0x34), material, race_word(car + 0xa2), race_word(car + 0xae), race_word(car + 0xb2),
                            race_word(car + 0xbe), race_word(car + 0xc0), race_word(car + 0xc2), race_word(car + 0xc8));
            }
            std::printf("]");
        }
        if (game_->frame.pc == 0x87156e) {
            const auto driver = peek32(XTR_GARAGE_DRIVER);
            std::printf(",\"garage_seat\":%u,\"garage_cash\":%u,\"garage_points\":%u,\"garage_option\":%u,"
                        "\"garage_upgrades\":[%u,%u,%u,%u,%u]",
                        unsigned(peek16(XTR_GARAGE_SEAT)), peek32(driver + 8),
                        unsigned(peek16(driver + 6)), unsigned(peek16(XTR_GARAGE_MENU + 0x16)),
                        unsigned(peek16(driver + 0xe)), unsigned(peek16(driver + 0x10)),
                        unsigned(peek16(driver + 0x12)), unsigned(peek16(driver + 0x14)),
                        unsigned(peek16(driver + 0x16)));
        }
        std::puts("}");
        std::fflush(stdout);
    }

    std::span<const u8> race_frame() const {
        const auto& canvas = game_->renderer.canvas;
        if (canvas.pixels) {
            const auto rows = static_cast<size_t>(canvas.rows) * canvas.count;
            const auto pitch = xtr_race_canvas_pitch(&canvas);
            const auto implicit = canvas.clear_sky_rows;
            if (pitch == canvas.columns && std::none_of(implicit, implicit + canvas.count, [](auto n) { return n != 0; }))
                return {canvas.pixels, rows * canvas.columns};
            packed_race_.resize(rows * canvas.columns);
            for (size_t view = 0; view < canvas.count; ++view) {
                const auto offset = view * canvas.rows;
                auto* dest = packed_race_.data() + offset * canvas.columns;
                std::fill_n(dest, static_cast<size_t>(implicit[view]) * canvas.columns, XTR_SKY_INDEX);
                for (size_t y = implicit[view]; y < canvas.rows; ++y)
                    std::copy_n(canvas.pixels + (offset + y) * pitch, canvas.columns, dest + y * canvas.columns);
            }
            return packed_race_;
        }
        return {game_->indices, game_->indexed_bytes};
    }

    void save_race_frame(const fs::path& path) const {
        const auto bytes = race_frame();
        if (bytes.empty()) return;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) throw std::runtime_error("Could not write native Race frame " + path.string());
    }

    void save_race_telemetry(const fs::path& path) const {
        if (!game_->racing) return;
        constexpr u32 player = 0x8e16da;
        std::ofstream out(path);
        out << "{\"frames\":" << game_->race_frames
            << ",\"engine_class\":" << peek16(0x8785f4)
            << ",\"x\":" << static_cast<std::int32_t>(peek32(player + 0x6c))
            << ",\"z\":" << static_cast<std::int32_t>(peek32(player + 0x70))
            << ",\"lap\":" << peek16(player + 0xa2)
            << ",\"rank\":" << peek16(player + 0xaa)
            << ",\"time\":" << static_cast<std::int16_t>(peek16(player + 0x9a))
            << ",\"paused\":" << (race_paused() ? "true" : "false")
            << ",\"option\":" << peek16(0x90cee6)
            << ",\"countdown\":" << static_cast<std::int16_t>(peek16(0x90ecc4));
        if (std::getenv("XTR_TEST_PAUSE_TRACE")) {
            out << ",\"page\":" << peek16(XTR_PAUSE_PAGE)
                << ",\"camera_height\":" << peek16(0x8e1436)
                << ",\"horizon\":" << peek16(0x8e1438)
                << ",\"frame_cap\":" << peek16(0x8e14b4)
                << ",\"panorama\":" << static_cast<std::int16_t>(peek16(0x8e143a))
                << ",\"dust\":" << static_cast<std::int16_t>(peek16(0x8dfa70))
                << ",\"lap_times\":" << static_cast<std::int16_t>(peek16(XTR_PAUSE_LAP_TIMES));
        }
        if (std::getenv("XTR_TEST_CAMERA_TRACE")) {
            out << ",\"extra_camera\":" << peek16(0x8e1ecc)
                << ",\"extra_source\":" << peek32(0x8e1ece)
                << ",\"extra_mode\":" << static_cast<std::int16_t>(peek16(0x8e1ed2))
                << ",\"extra_pan\":" << static_cast<std::int16_t>(peek16(0x8e1ed4))
                << ",\"extra_yaw\":" << static_cast<std::int16_t>(peek16(0x8e1ed8))
                << ",\"extra_x\":" << peek16(0x8e1e78)
                << ",\"extra_z\":" << peek16(0x8e1e7c)
                << ",\"view_rows\":" << peek16(0x8e142a);
        }
        out << "}\n";
        if (!out) throw std::runtime_error("Could not write native Race telemetry " + path.string());
    }

    void save_track_witness(const fs::path& path) {
        if (xtr_frontend_art_scene(game_->art) != XTR_SCENE_PREVIEW) return;
        const auto track = read32(0x87862a); // preferences + $38
        if (!track) return;
        const auto size = u32(read16(track)) * read16(track + 2);
        if (!size || size > 0x40000) throw FatalError{"invalid track dimensions", track};
        const auto tiles = read32(track + 0x5c);
        const auto surface = read32(track + 0x64);
        if (!tiles || !surface) throw FatalError{"missing track map data", track};
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            std::vector<u8> bytes(length);
            for (u32 i = 0; i < length; ++i) bytes[i] = read8(address + i);
            out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        };
        // Compare only pointer-free fields and logical data. Native allocation
        // addresses are not part of the track format or the rendering result.
        save(track, 0x5c);
        save(tiles, size * 4);
        save(surface, 0x20000);
        if (std::getenv("XTR_TEST_TRACK_INDEX")) {
            // Paired loader checks use the same arena and compare these
            // derived buffers, including the original relocated references.
            const auto wall_grid = read32(track + 0x60);
            if (!wall_grid) throw FatalError{"missing track wall grid", track};
            save(wall_grid, XTR_TRACK_WALL_GRID_BYTES);
            save(track + 0xca, 0x48); // Shape, variant and animated shape lists.
            const auto objects = read16(track + 0xbe);
            const auto prototypes = read16(track + 0xc0);
            if (objects) save(read32(track + 0xc2), 16u * objects);
            if (prototypes) save(read32(track + 0xc6), 36u * prototypes);
        }
        if (!out) throw std::runtime_error("Could not write native track witness " + path.string());
    }

    void save_tile_witness(const fs::path& path) {
        const auto track = read32(0x8e1fa2);
        const auto margin = read32(XTR_RACING_LIBRARY + 0x51c);
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(track + 0x112, 4);
        save(track + 0x152, 7 * 4);
        save(read32(track + 0x6c), XTR_TRACK_TILE_LOOKUP_BYTES);
        save(read32(track + 0x5c) - margin / 2, XTR_TRACK_TILE_COUNT * 4 + margin);
        for (unsigned slot = 0; slot < 7; ++slot)
            if (const auto bank = read32(track + 0x152 + slot * 4))
                save(bank, XTR_TRACK_TILE_BANK_BYTES);
        if (!out) throw std::runtime_error("Could not write native tile witness " + path.string());
    }

    void save_sound_bank_witness(const fs::path& path) {
        const auto track = read32(0x8e1fa2);
        const auto body_size = read32(track + 0x1ca);
        const auto table_size = read32(track + 0x1ce);
        if (!body_size || !table_size)
            throw FatalError{"missing live XTR sound bank", track};
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(track_memory(read32(track + 0x14e), table_size)),
                  table_size);
        out.write(reinterpret_cast<const char*>(track_memory(read32(track + 0x14a), body_size)),
                  body_size);
        if (!out) throw std::runtime_error("Could not write native sound bank witness " + path.string());
    }

    void save_projection_witness(const fs::path& path) {
        const auto horizon = read16(0x8e1438);
        if (horizon < 2 || horizon > XTR_PROJECTION_MAX_HORIZON)
            throw FatalError{"invalid XTR horizon for the projection witness", 0x8e1438};
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(0x8e1436, 4);
        save(0x8e14da, 8);
        save(0x8e4170, (horizon - 1u) * 8u + 4u);
        for (const u32 bank : {0x902230u, 0x902234u, 0x902238u})
            save(read32(bank) - 8, 8);
        if (!out) throw std::runtime_error("Could not write XTR projection witness " + path.string());
    }

    void save_race_setup_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(0x8e1404, 0x176); // Race rules, clock, view and lap state.
        save(0x8e157a, 9 * 0x2c); // Driver tuning and the first car's header.
        save(0x8e16da, 9 * 0xe2); // Eight cars and the extra camera car.
        save(0x8e1ecc, 0x184); // Grid, course pointers and start order.
        save(0x90d72e, 4); // Items and race-start state.
        save(0x90fa18, 8); // Arena setting, demo input and its control flag.
        save(0x90fb20, 4); // Per-race assists.
        save(0x8dfa80, 4); // Selected renderer resource profile.
        save(0x8df6e8, 0x1c5 * 2); // Lap-record tables carried into Race.
        save(0x912c2a, 0x11a); // Packed control maps.
        save(0x912e14, 0x400); // Raw key lookup.
        save(0x90f9e8, 32); // Inactive local viewport slots.
        save(0x902348, 0x2a); // Scene aliases and object count.
        save(0x91ef3c, 8 * 0x108); // Initial palette words used by legacy display lists.
        save(0x902372, 8 * 0x1e8); // Car dust buffers before driving.
        save(0x9047e8, 2); // Last active course object.
        const auto track = read32(0x8e1fa2);
        const auto objects = read16(track + 0xbe);
        if (objects) save(read32(track + 0xc2), 16u * objects);
        save(0x8dcec2, XTR_RACE_HEAP_BYTES); // Original Race allocation registry.
        save(0x8dd1e2, 4); // Registry's wrapping address sum.
        save(0x902224, 0x2c); // Rotating raster banks and scratch allocations.
        const bool wide = read16(0x8e144c) != 0;
        const bool swapped = wide && (read16(0x8e143e) & 0x8000u);
        for (unsigned i = 0; i < 10; ++i) {
            if (!wide && i >= 6 && i < 9) continue;
            const auto address = read32(0x902224 + i * 4u);
            const u32 bytes = i < 3 ? (wide ? 0x14000 : 0x5000) :
                i < 6 ? (swapped ? 0x14000 : wide ? 0xa000 : 0x5000) :
                i < 9 ? (swapped ? 0xa000 : 0x14000) : (wide ? 0x5000 : 0x2800);
            save(address, bytes);
        }
        if (!out) throw std::runtime_error("Could not write XTR race setup witness " + path.string());
    }

    void save_race_viewport_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(0x8df6e4, 4); // Active profile pointer.
        save(0x8df6e8, 0x380); // Both mutable profile banks.
        save(0x8dfa68, 8); // Profile selectors.
        save(0x8e1424, 0x20); // Viewport dimensions and scale.
        save(0x91b6a0, 0x82); // Camera-relative status placement.
        save(0x91f77c, 0xa2); // The old display geometry words.
        save(0x91fa72, 1);
        save(0x91088e, 0x14); // Raster entry and data aliases.
        save(0x911a7a, 4); // Raster table alias.
        save(0x8e1440, 0x28); // Profile resources and row span.
        save(0x8e1514, 8); // Viewport strides.
        save(0x902340, 8); // Active draw-bank cursor.
        save(read32(0x8e1450), 0x1f40); // Retained display scratch.
        if (!out) throw std::runtime_error("Could not write XTR race viewport witness " + path.string());
    }

    void save_race_heap_exit_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(track_memory(0x8dcec2, XTR_RACE_HEAP_BYTES)), XTR_RACE_HEAP_BYTES);
        out.write(reinterpret_cast<const char*>(track_memory(0x8dd1e2, 4)), 4);
        out.write(reinterpret_cast<const char*>(track_memory(0x8dce9a, 2)), 2);
        if (!out) throw std::runtime_error("Could not write XTR Race heap exit witness " + path.string());
    }

    void save_race_lifecycle_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(0x8df1b4, 8); // Workspace base and saved Race frame.
        save(0x8dd1e6, 1); // Cold hardware-probe byte.
        save(0x8dd222, 4);
        save(0x8dd238, 4);
        save(0x8dce92, 10); // Display continuation and ownership.
        save(0x8e1f60, 4); // Shared Race settings pointer.
        save(0x8e1f72, 4); // Shared library token.
        save(0x8e1fa2, 4); // Active course.
        save(0x8e14a4, 2); // Active display flag.
        save(0x902224, 0x2c); // Draw-bank bases and offsets.
        save(0x91fa3e, 6 * 8); // Retained display-list records.
        save(0x920302, 1); // Race sound active.
        if (!out) throw std::runtime_error("Could not write XTR Race lifecycle witness " + path.string());
    }

    void save_race_field_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(0x8e14a4, 0x9c); // Ready/done words, phase, counters, and view state.
        save(0x8e16da, 9 * 0xe2); // Eight cars and the additional camera.
        save(0x902340, 8); // Three-buffer ring.
        save(0x91cd88, 8); // Both original random streams.
        save(0x902356, 2); // Selected field-effect word.
        save(0x90fa08, 18); // Timed notices and finish rollout.
        save(0x9202b0, 0x58); // Field sound scheduler state.
        const auto course = read32(0x8e1fa2);
        const auto ranges = read16(course + 0xa4);
        for (unsigned i = 0; i < ranges; ++i)
            save(read32(course + 0x84 + 4u * i), read32(course + 0x17a + 4u * i));
        if (!out) throw std::runtime_error("Could not write XTR field witness " + path.string());
    }

    void save_race_palette_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        for (const auto colour : game_->palette) {
            const char rgb[]{static_cast<char>(colour >> 16), static_cast<char>(colour >> 8), static_cast<char>(colour)};
            out.write(rgb, sizeof rgb);
        }
        if (!out) throw std::runtime_error("Could not write XTR palette witness " + path.string());
    }

    void save_race_object_witnesses(const fs::path& output, unsigned field) {
        const auto course = read32(0x8e1fa2);
        const auto count = read16(course + 0xc0);
        const auto name = std::to_string(field) + ".bin";
        std::ofstream prototypes(output / ("prototypes-" + name), std::ios::binary);
        std::ofstream shapes(output / ("shapes-" + name), std::ios::binary);
        if (count) {
            const auto bytes = count * XTR_COURSE_PROTOTYPE_BYTES;
            prototypes.write(reinterpret_cast<const char*>(track_memory(read32(course + 0xc6), bytes)), bytes);
        }
        for (unsigned i = 0; i < 6; ++i) {
            const auto sprite = read32(course + 0xfa + 4u * i);
            if (!sprite) break;
            shapes.write(reinterpret_cast<const char*>(track_memory(sprite, XTR_COURSE_SHAPE_HEADER_BYTES)),
                         XTR_COURSE_SHAPE_HEADER_BYTES);
        }
        if (!prototypes || !shapes) throw std::runtime_error("Could not write XTR course object witnesses for " + name);
    }

    void save_race_effect_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 base, u32 bytes) {
            out.write(reinterpret_cast<const char*>(track_memory(base, bytes)), bytes);
        };
        save(0x904482, 2 + XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES);
        save(0x9047e6, 2);
        save(0x903b1e, 150 * 16); // Rendered temporary objects.
        save(0x903558, 2 + XTR_PROJECTILE_SLOTS * XTR_PROJECTILE_BYTES);
        for (const u32 alias : {0x905370u, 0x905394u}) {
            const auto shape = read32(alias);
            if (shape) save(shape, XTR_COURSE_SHAPE_HEADER_BYTES); // Two shared pickup sprite clocks.
        }
        save(0x902372, XTR_DUST_CARS * XTR_DUST_BANK_BYTES);
        if (!out) throw std::runtime_error("Could not write XTR race effects witness " + path.string());
    }

private:
    mutable std::vector<u8> packed_race_;
    u8* track_memory(u32 at, u32 size) const {
        if (auto* bytes = xtr_storage_write_span(&game_->storage, at, size)) return bytes;
        throw FatalError{"track loader buffer is outside its storage range", at};
    }

    const u8* read_bytes(u32 at, u32 size) const {
        if (const auto* p = xtr_storage_read_span(&game_->storage, at, size)) return p;
        throw MemoryFault{at, true};
    }

    u8 peek8(u32 at) const { return xtr_storage_peek8(&game_->storage, at); }
    u16 peek16(u32 at) const { return xtr_storage_peek16(&game_->storage, at); }
    u32 peek32(u32 at) const { return xtr_storage_peek32(&game_->storage, at); }

    u8 read8(u32 at) const { return *read_bytes(at, 1); }
    u16 read16(u32 at) const {
        if (at & 1u) throw MemoryFault{at, true};
        const auto* p = read_bytes(at, 2);
        return u16(u16(p[0]) << 8 | p[1]);
    }
    u32 read32(u32 at) const {
        if (at & 1u) throw MemoryFault{at, true};
        if (const auto* p = xtr_storage_read_span(&game_->storage, at, 4))
            return HostStorage::longword(p);
        const u32 high = read16(at);
        return high << 16 | read16(at + 2);
    }

    static constexpr u32 menu_preferences = XTR_BOOT_PREFERENCES;
    static constexpr u32 module_choice = menu_preferences + 0x12;
    std::unique_ptr<XtrGame, decltype(&xtr_game_close)> game_{nullptr, xtr_game_close};
    bool trace_items_ = false;
    bool trace_season_ = false;
    bool trace_course_ = false;
};

std::array<char, 3> screen_rgb(u32 colour) {
    return {static_cast<char>(colour >> 16), static_cast<char>(colour >> 8), static_cast<char>(colour)};
}

void screenshot(const fs::path& out, const ReplayImage& screen) {
    std::ofstream file(out, std::ios::binary);
    file << "P6\n" << screen.width << ' ' << screen.height << "\n255\n";
    for (unsigned y = 0; y < screen.height; ++y) {
        for (const auto colour : screen.row(y)) {
            const auto rgb = screen_rgb(colour);
            file.write(rgb.data(), rgb.size());
        }
    }
    if (!file) throw std::runtime_error("Could not write frontend screen " + out.string());
}

void digest_frames(std::ostream& out, unsigned field, const ReplayImage& screen, std::span<const u8> road) {
    // FNV-1a of each frame's pixels, in the same order as the raw captures.
    constexpr std::uint64_t offset = UINT64_C(0xcbf29ce484222325);
    auto byte = [](std::uint64_t hash, u8 data) { return (hash ^ data) * UINT64_C(0x100000001b3); };
    std::uint64_t rgb = offset;
    for (unsigned y = 0; y < screen.height; ++y)
        for (const auto colour : screen.row(y))
            for (unsigned char channel : screen_rgb(colour)) rgb = byte(rgb, channel);
    out << std::dec << field << ' ' << std::hex << rgb;
    if (!road.empty()) {
        std::uint64_t indexed = offset;
        for (const auto pixel : road) indexed = byte(indexed, pixel);
        out << ' ' << indexed;
    }
    out << '\n';
    if (!out) throw std::runtime_error("Could not write FrontEnd frame digests");
}

std::uint64_t storage_digest(const XtrNativeStorage& s) {
    std::uint64_t hash = UINT64_C(0xcbf29ce484222325);
    const auto append = [&](const u8* data, std::size_t size) {
        for (std::size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * UINT64_C(0x100000001b3);
    };
    if (s.front) append(s.front, XTR_LOW_END);
    if (s.race) append(s.race, XTR_RACE_END - XTR_LOW_END);
    if (s.sound) append(s.sound, XTR_DATA_PAGE);
    return hash;
}

unsigned number(const char* value) {
    const std::string_view text(value);
    unsigned result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || result > 500000)
        throw std::runtime_error("Invalid FrontEnd playback field");
    return result;
}

std::runtime_error sdl_error(const char* reason) {
    return std::runtime_error(std::string(reason) + " - " + SDL_GetError());
}

fs::path utf8_path(std::string_view bytes) {
    return fs::path(std::u8string(bytes.begin(), bytes.end()));
}

void retain_crash_report(const Frontend* frontend, const char* reason, std::optional<u32> address = {}) {
    if (frontend) xtr_game_save_crash(frontend->native_game(), reason, address.has_value(), address.value_or(0));
}

class SdlView {
public:
    SdlView() : view_(xtr_sdl_view_create("Ultimate XTreme Racing | Arrows and Space",
                                        xtr::width, xtr::screen_height), xtr_sdl_view_destroy) {
        if (!view_) throw sdl_error("Create XTR display");
    }

    void show(const ReplayImage& screen) {
        int width = 0, height = 0;
        if (!xtr_sdl_view_size(view_.get(), &width, &height) ||
            !xtr_sdl_view_present_pitched(view_.get(), screen.pixels.get(), static_cast<int>(screen.width),
                                         static_cast<int>(screen.height), screen.pitch,
                                         xtr_aspect_fit_ui(screen.width, screen.height, width, height)))
            throw sdl_error("Present chunky XTR frame");
    }

private:
    std::unique_ptr<XtrSdlView, decltype(&xtr_sdl_view_destroy)> view_;
};

void replay(Frontend& frontend, int argc, char** argv, bool present) {
    std::ifstream input(argv[5]);
    std::string line;
    if (!std::getline(input, line) || (line != "E9K_INPUT_V1" && line != "E9K_INPUT_V1\r"))
        throw std::runtime_error("Invalid E9K input header");
    struct Control { u16 bit; u8 port, key; bool pressed; };
    std::multimap<unsigned, Control> events;
    while (std::getline(input, line)) {
        if (line.empty() || line == "\r") continue;
        std::istringstream row(line);
        char time, device;
        unsigned field, port, button, pressed, mods;
        Control event{};
        if (row >> time >> field >> device && time == 'F') {
            if (device == 'J' && row >> port >> button >> pressed && port < XTR_CONTROL_SLOTS) {
                static constexpr u16 bits[]{16, 32, 0, 0, 1, 2, 4, 8, 64, 128, 256, 512};
                if (button < std::size(bits)) event.bit = bits[button];
                event.port = static_cast<u8>(port < 2 ? 1 - port : port);
            }
            else if (device == 'K' && row >> button >> port >> mods >> pressed && !port && !mods) {
                event.key = xtr_replay_raw_key(button);
            }
        }
        if ((!event.bit && !event.key) || pressed > 1)
            throw std::runtime_error("Unsupported FrontEnd playback input: " + line);
        event.pressed = pressed != 0;
        events.emplace(field, event);
    }
    const unsigned start = number(argv[6]);
    const fs::path output(argv[7]);
    fs::create_directories(output);
    std::vector<unsigned> frames;
    for (int i = 8; i < argc; ++i) {
        const auto field = number(argv[i]);
        if (field <= start || (!frames.empty() && field <= frames.back()))
            throw std::runtime_error("Playback frames must follow the startup field in order");
        frames.push_back(field);
    }
    XtrInputFrame controls{};
    ReplayImage screen;
    const auto* resize_at = std::getenv("XTR_TEST_RESIZE_FIELD");
    const auto* resize_to = std::getenv("XTR_TEST_RESIZE_COLUMNS");
    const auto* resize_rows = std::getenv("XTR_TEST_RESIZE_ROWS");
    if (!!resize_at != !!resize_to) throw std::runtime_error("Both test resize settings are required");
    const unsigned resize_field = resize_at ? number(resize_at) : 0;
    const unsigned resize_columns = resize_to ? number(resize_to) : xtr::width;
    const unsigned resize_height = resize_rows ? number(resize_rows) : 0;
    if (resize_columns < xtr::width || resize_columns > XTR_RACE_MAX_COLUMNS ||
        (resize_height ? resize_height < xtr::screen_height || resize_height > XTR_RACE_MAX_ROWS : resize_columns % 4) ||
        resize_columns * resize_height > XTR_RACE_MAX_PIXELS)
        throw std::runtime_error("Invalid XTR test resize dimensions");
    unsigned i = 0, race_presents = 0;
    std::optional<SdlView> view;
    if (present) view.emplace();
    std::ofstream audio, music_audio, music_state, frame_digests, storage_digests, motion_digests;
    const bool smooth = std::getenv("XTR_TEST_SMOOTH_MOTION") != nullptr;
    const auto* motion_hz_option = std::getenv("XTR_TEST_MOTION_HZ");
    const unsigned motion_hz = motion_hz_option ? number(motion_hz_option) : 60;
    if (!motion_hz || motion_hz > 1000) throw std::runtime_error("Invalid XTR replay presentation rate");
    const unsigned divisor = std::gcd(motion_hz, 50u);
    const unsigned field_slots = motion_hz / divisor, present_slots = 50u / divisor;
    unsigned motion_frames = 0;
    Uint64 motion_total_ns = 0;
    Uint64 raster_total_ns = 0;
    Uint64 motion_peak_ns = 0;
    bool motion_painted = false;
    unsigned next_motion = 0;
    if (smooth) {
        frontend.native_game()->renderer.smooth = true;
        motion_digests.open(output / "motion-digests.txt");
        if (!motion_digests) throw std::runtime_error("Could not open XTR motion digests");
    }
    if (std::getenv("XTR_TEST_STORAGE_DIGESTS")) {
        storage_digests.open(output / "storage-digests.txt");
        if (!storage_digests) throw std::runtime_error("Could not open XTR storage digests");
    }
    if (std::getenv("XTR_TEST_FRAME_DIGESTS")) {
        frame_digests.open(output / "frame-digests.txt");
        if (!frame_digests) throw std::runtime_error("Could not open FrontEnd frame digests");
    }
    bool capture_tiles = std::getenv("XTR_TEST_TRACK_TILES") != nullptr;
    bool capture_sound_bank = std::getenv("XTR_TEST_COURSE_SOUND") != nullptr;
    const bool capture_projection = std::getenv("XTR_TEST_RACE_PROJECTION") != nullptr;
    const bool capture_setup = std::getenv("XTR_TEST_RACE_SETUP") != nullptr;
    const bool capture_lifecycle = capture_setup || std::getenv("XTR_TEST_RACE_LIFECYCLE") != nullptr;
    const bool capture_fields = std::getenv("XTR_TEST_RACE_FIELDS") != nullptr;
    const bool capture_setup_options = std::getenv("XTR_TEST_SETUP_OPTIONS") != nullptr;
    const bool capture_controllers = std::getenv("XTR_TEST_CONTROL_MAP") != nullptr;
    auto open_pcm = [&](const char* env, const char* file, std::ofstream& stream) {
        const auto* value = std::getenv(env);
        if (!value) return 0u;
        const unsigned from = number(value);
        if (from <= start || from > frames.back() || frames.back() - from >= 650)
            throw std::runtime_error("XTR PCM capture needs a replay window of at most 650 fields");
        stream.open(output / file, std::ios::binary);
        if (!stream) throw std::runtime_error("Could not create XTR PCM capture");
        return from;
    };
    const auto audio_from = open_pcm("XTR_TEST_AUDIO_FROM", "race-s16le.pcm", audio);
    const auto music_from = open_pcm("XTR_TEST_MUSIC_FROM", "music-s16le.pcm", music_audio);
    if (music_from) {
        music_state.open(output / "music-state.txt", std::ios::binary);
        if (!music_state) throw std::runtime_error("Could not create XTR music-state capture");
    }
    auto write_pcm = [](std::ofstream& stream, const PcmField& pcm) {
        std::array<u16, PcmField{}.size()> bytes;
        std::transform(pcm.begin(), pcm.end(), bytes.begin(), [](auto sample) {
            return SDL_Swap16LE(static_cast<u16>(sample));
        });
        stream.write(reinterpret_cast<const char*>(bytes.data()), sizeof(bytes));
        if (!stream) throw std::runtime_error("Could not write XTR PCM capture");
    };
    for (unsigned field = start + 1; i < frames.size(); ++field) {
        if (field == resize_field) {
            if (!xtr_race_configure_canvas(&frontend.native_game()->renderer, resize_columns, resize_height))
                throw std::bad_alloc{};
        }
        const auto [first, past] = events.equal_range(field);
        controls.pressed_key = 0;
        for (auto event = first; event != past; ++event) {
            const auto next = event->second;
            if (next.key) {
                if (next.pressed && !controls.key[next.key] && !controls.pressed_key)
                    controls.pressed_key = next.key;
                controls.key[next.key] = next.pressed;
            } else if (next.pressed) controls.port[next.port] |= next.bit;
            else controls.port[next.port] &= ~next.bit;
        }
        controls.navigation = static_cast<u8>((controls.port[1] & 31u) |
            (controls.key[0x4c] ? 1 : 0) | (controls.key[0x4d] ? 2 : 0) |
            (controls.key[0x4f] ? 4 : 0) | (controls.key[0x4e] ? 8 : 0) |
            ((controls.key[0x44] || controls.key[0x40]) ? 16 : 0) |
            (controls.key[0x45] ? XTR_INPUT_ESCAPE : 0) | (controls.key[0x5f] ? XTR_INPUT_HELP : 0));
        const auto previous_frame = frontend.race_frames();
        const bool was_racing = frontend.race_started();
        const bool was_paused = capture_setup && frontend.race_paused();
        try {
            frontend.tick(controls);
        } catch (...) {
            std::fprintf(stderr, "FrontEnd playback field %u, state %u, callback $%08x, menu $%08x\n", field,
                         frontend.state(), frontend.callback(), frontend.menu());
            throw;
        }
        const bool capture = field == frames[i];
        if (capture_lifecycle && !was_racing && frontend.race_started()) {
            if (capture_setup) frontend.save_race_setup_witness(output / ("race-setup-" + std::to_string(field) + ".bin"));
            frontend.save_race_lifecycle_witness(output / ("race-open-" + std::to_string(field) + ".bin"));
        }
        if (capture_setup && frontend.race_started() &&
            (!was_racing || (was_paused && !frontend.race_paused())))
            frontend.save_race_viewport_witness(output / ("viewport-" + std::to_string(field) + ".bin"));
        if (capture_lifecycle && was_racing && !frontend.race_started()) {
            frontend.save_race_heap_exit_witness(output / ("race-heap-exit-" + std::to_string(field) + ".bin"));
            frontend.save_race_lifecycle_witness(output / ("race-close-" + std::to_string(field) + ".bin"));
        }
        if (audio_from) {
            const auto pcm = frontend.mix_race_audio();
            if (field >= audio_from) write_pcm(audio, pcm);
        }
        if (music_from) {
            const auto pcm = frontend.mix_music();
            if (field >= music_from) {
                write_pcm(music_audio, pcm);
                frontend.write_music_witness(music_state, field);
            }
        }
        const auto* game = frontend.native_game();
        const bool live_motion = smooth && frontend.race_started() && !frontend.race_paused() &&
                                 game->renderer.canvas.output_height;
        const auto before_render = capture && storage_digests.is_open() ? storage_digest(game->storage) : 0;
        // Use an exact common time base for 50 game fields and N views per second.
        if (live_motion) {
            const auto begin = field * field_slots;
            if (!motion_painted) next_motion = begin;
            for (; next_motion < begin + field_slots; next_motion += present_slots) {
                const auto scene = game->renderer.scene;
                const auto capacity = game->renderer.scene_capacity;
                const auto canvas = game->renderer.wide_pixels;
                const auto bytes = game->renderer.wide_capacity;
                const auto t0 = SDL_GetTicksNS();
                frontend.compose(screen, (next_motion - begin) * XTR_RACE_BLEND_ONE / field_slots, &raster_total_ns);
                if (view) view->show(screen);
                const auto cost = SDL_GetTicksNS() - t0;
                if (game->renderer.scene != scene || game->renderer.scene_capacity != capacity ||
                    game->renderer.wide_pixels != canvas || game->renderer.wide_capacity != bytes)
                    throw std::runtime_error("XTR interpolation replaced a renderer buffer");
                motion_total_ns += cost;
                motion_peak_ns = std::max(motion_peak_ns, cost);
                ++motion_frames;
                if (capture) digest_frames(motion_digests, next_motion, screen, {});
            }
            motion_painted = true;
        } else motion_painted = false;
        const bool show = view && !live_motion && (!frontend.race_started() || frontend.race_paused() ||
                                                   frontend.race_frames() != previous_frame);
        if (capture || show) frontend.compose(screen);
        if (show) {
            SDL_PumpEvents();
            view->show(screen);
            if (frontend.race_started()) ++race_presents;
        }
        if (capture) {
            if (storage_digests.is_open()) {
                if (before_render != storage_digest(game->storage))
                    throw std::runtime_error("XTR presentation modified game storage at field " + std::to_string(field));
                storage_digests << std::dec << field << ' ' << std::hex << before_render << '\n';
            }
            if (capture_controllers)
                frontend.save_controller_witness(output / ("controls-" + std::to_string(field) + ".bin"));
            if (capture_setup_options)
                frontend.save_setup_witness(output / ("setup-" + std::to_string(field) + ".txt"));
            if (frontend.race_started()) {
                if (capture_tiles) {
                    frontend.save_tile_witness(output / "race-tiles.bin");
                    capture_tiles = false;
                }
                if (capture_sound_bank) {
                    frontend.save_sound_bank_witness(output / "race-sound-bank.bin");
                    capture_sound_bank = false;
                }
                if (capture_projection)
                    frontend.save_projection_witness(output / ("projection-" + std::to_string(field) + ".bin"));
                if (capture_fields) {
                    frontend.save_race_field_witness(output / ("field-" + std::to_string(field) + ".bin"));
                    frontend.save_race_palette_witness(output / ("palette-" + std::to_string(field) + ".rgb"));
                    frontend.save_race_object_witnesses(output, field);
                    frontend.save_race_effect_witness(output / ("effects-" + std::to_string(field) + ".bin"));
                }
                if (!frame_digests.is_open())
                    frontend.save_race_frame(output / ("road-" + std::to_string(field) + ".idx"));
                frontend.save_race_telemetry(output / ("race-" + std::to_string(field) + ".json"));
            } else {
                frontend.save_track_witness(output / ("track-" + std::to_string(field) + ".bin"));
            }
            if (frame_digests.is_open())
                digest_frames(frame_digests, field, screen,
                              frontend.race_started() ? frontend.race_frame() : std::span<const u8>{});
            else screenshot(output / ("frame-" + std::to_string(field) + ".ppm"), screen);
            std::printf("Field %u, state %u, callback $%08x, menu $%08x, PC $%08x\n", field,
                        frontend.state(), frontend.callback(), frontend.menu(), frontend.pc());
            ++i;
        }
    }
    if (view) std::printf("%u Race frames presented through SDL\n", race_presents);
    if (motion_frames)
        std::printf("%u interpolated race frames, mean %.3f ms and peak %.3f ms per draw\n", motion_frames,
                    static_cast<double>(motion_total_ns) / motion_frames / 1000000.0, motion_peak_ns / 1000000.0);
    if (motion_frames)
        std::printf("Mean indexed render %.3f ms, composition%s %.3f ms\n",
                    static_cast<double>(raster_total_ns) / motion_frames / 1000000.0, view ? " and SDL" : "",
                    static_cast<double>(motion_total_ns - raster_total_ns) / motion_frames / 1000000.0);
    frontend.report_race_probes();
    std::printf("%u Race frames. No translated code, interpreter or chipset\n",
                frontend.race_frames());
}

void probe_controller(Frontend& frontend, unsigned start, unsigned end, bool present) {
    if (end <= start) throw std::runtime_error("Invalid XTR controller probe field range");
    ReplayImage screen;
    std::optional<SdlView> view;
    if (present) view.emplace();
    frontend.controller_probe(start);
    for (unsigned field = start + 1; field <= end; ++field) {
        // Ordinary joystick masks remain valid. An optional :KEY suffix
        // is one libretro keyboard edge, using the same map as a replay tape.
        char token[32];
        const auto read = std::scanf("%31s", token);
        if (read == EOF) return;
        if (read != 1) throw std::runtime_error("Invalid XTR controller probe mask");
        const std::string_view field_input(token);
        const auto colon = field_input.find(':');
        const auto mask = field_input.substr(0, colon);
        unsigned nav = 0;
        const auto value = std::from_chars(mask.data(), mask.data() + mask.size(), nav);
        if (value.ec != std::errc{} || value.ptr != mask.data() + mask.size() || nav > 127)
            throw std::runtime_error("Invalid XTR controller probe mask");
        XtrInputFrame input{};
        input.navigation = static_cast<u8>(nav);
        input.port[1] = nav & 31u;
        if (colon != std::string_view::npos) {
            const auto key = field_input.substr(colon + 1);
            unsigned code = 0;
            const auto parsed = std::from_chars(key.data(), key.data() + key.size(), code);
            const auto raw = xtr_replay_raw_key(code);
            if (parsed.ec != std::errc{} || parsed.ptr != key.data() + key.size() || !raw)
                throw std::runtime_error("Invalid XTR controller probe key");
            input.pressed_key = raw;
            input.key[raw] = 1;
        }
        const auto previous = frontend.race_frames();
        try {
            frontend.tick(input);
        } catch (...) {
            std::fprintf(stderr, "Controller probe stopped at field %u\n", field);
            throw;
        }
        if (view && (!frontend.race_started() || frontend.race_paused() || frontend.race_frames() != previous)) {
            frontend.compose(screen);
            view->show(screen);
        }
        frontend.controller_probe(field);
    }
}
}

extern "C" int xtr_replay_main(int argc, char** argv) {
    const bool present = argc > 1 && std::string_view(argv[argc - 1]) == "--present";
    if (present) --argc;
    const bool playback = argc >= 9 && std::string_view(argv[4]) == "--replay";
    const bool probe = argc == 7 && std::string_view(argv[4]) == "--controller-probe";
    if (!playback && !probe) {
        std::fputs("Usage: xtr_frontend FrontEnd.xtrp ASSET_DIR ART_DIR "
                   "[--replay INPUT START OUTPUT FIELD ... [--present] | "
                   "--controller-probe START END [--present]]\n", stderr);
        return 2;
    }
    std::unique_ptr<Frontend> frontend;
    try {
        fs::path save;
        if (const auto* path = std::getenv("XTR_TEST_SAVE_DIR")) save = utf8_path(path);
        frontend = std::make_unique<Frontend>(argv[1], argv[2], argv[3], save);
        if (const auto* option = std::getenv("XTR_TEST_DRAW_DISTANCE")) {
            const std::string_view distance(option);
            auto& range = frontend->native_game()->renderer.distance;
            if (distance == "full") range = XTR_DRAW_FULL;
            else if (distance == "extended") range = XTR_DRAW_EXTENDED;
            else if (distance == "original") range = XTR_DRAW_ORIGINAL;
            else throw std::runtime_error("Invalid XTR test draw distance");
        }
        const auto* height = std::getenv("XTR_TEST_RACE_ROWS");
        const auto rows = height ? number(height) : 0;
        if (const auto* width = std::getenv("XTR_TEST_RACE_COLUMNS")) {
            const auto columns = number(width);
            if (columns < xtr::width || columns > XTR_RACE_MAX_COLUMNS ||
                (rows ? rows < xtr::screen_height || rows > XTR_RACE_MAX_ROWS : columns % 4) ||
                columns * rows > XTR_RACE_MAX_PIXELS)
                throw std::runtime_error("Invalid XTR test race dimensions");
            if (!xtr_race_configure_canvas(&frontend->native_game()->renderer, columns, rows)) throw std::bad_alloc{};
        } else if (height) {
            throw std::runtime_error("XTR test race rows also need columns");
        }
        if (playback) replay(*frontend, argc, argv, present);
        else probe_controller(*frontend, number(argv[5]), number(argv[6]), present);
        return 0;
    } catch (const FatalError& error) {
        std::fprintf(stderr, "%s at $%08x\n", error.reason, error.address);
        retain_crash_report(frontend.get(), error.reason, error.address);
    } catch (const MemoryFault& fault) {
        std::fprintf(stderr, "Unexpected FrontEnd memory access at $%08x\n", fault.address);
        retain_crash_report(frontend.get(), fault.read ? "Invalid guest read" : "Invalid guest write", fault.address);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        retain_crash_report(frontend.get(), error.what());
    }
    return 1;
}
