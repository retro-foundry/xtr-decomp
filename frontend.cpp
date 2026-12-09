#include "blocks.hpp"
#include "frontend_art.hpp"
#include "frontend_init_contract.hpp"
#include "frontend_services.hpp"
#include "launch_input.h"
#include "race_clock.h"
#include "track_picker.h"
#include "lap_record.h"
#include "race_steering.h"
#include "race_throttle.h"
#include "race_surface.h"
#include "race_motion.h"
#include "race_ground.h"
#include "race_wall.h"
#include "race_car_contact.h"
#include "race_car_impulse.h"
#include "race_random.h"
#include "race_ai.h"
#include "race_ai_route.h"
#include "race_driver_input.h"
#include "race_view_pose.h"
#include "race_backdrop.h"
#include "race_projection.h"
#include "race_setup.h"
#include "race_setup_abi.hpp"
#include "race_heap.h"
#include "race_lifecycle.h"
#include "race_field.h"
#include "race_palette.h"
#include "race_object_motion.h"
#include "race_effects.h"
#include "race_projectile_abi.hpp"
#include "race_items_abi.hpp"
#include "race_item_contact_abi.hpp"
#include "race_track_contact_abi.hpp"
#include "race_car_motion_abi.hpp"
#include "race_car_recovery_abi.hpp"
#include "race_driver_notice_abi.hpp"
#include "race_extra_view_abi.hpp"
#include "race_control_scan_abi.hpp"
#include "race_start_signal_abi.hpp"
#include "race_hud_abi.hpp"
#include "race_arena_abi.hpp"
#include "race_raster.h"
#include "race_scene.h"
#include "race_sprite.h"
#include "race_sprite_art.h"
#include "race_sprite_view.h"
#include "race_checkpoints.h"
#include "race_results.h"
#include "race_export.h"
#include "cup_grid.h"
#include "cup_flow.h"
#include "single_opponents.h"
#include "menu_race.h"
#include "track_chunks.h"
#include "program_image.hpp"
#include "race_audio.hpp"
#include "race_sound_transport.h"
#include "tracker.h"
#include "setup_options_abi.hpp"
#include "control_editor.h"
#include "race_display.hpp"
#include "race_pause.hpp"
#include "race_pause_abi.hpp"
#include "race_display_scratch_abi.hpp"
#include "menu_frontend_abi.hpp"
#include "menu_text_abi.hpp"
#include "menu_driver_abi.hpp"
#include "menu_competition_abi.hpp"
#include "menu_preview.h"
#include "post_race.h"
#include "season_flow.h"
#include "finish_screen.h"
#include "startup_catalog.h"
#include "frontend_startup.h"
#include "race_ports.hpp"
#include "race_view.hpp"
#include "sdl_view.h"

#include <amiga_recomp/fragment_68020.hpp>
#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace arecomp;
namespace fs = std::filesystem;

class Frontend {
    static constexpr u32 dispatcher = xtr::menu_dispatch_entry;
    static constexpr u32 native_return = 0xfffffff0;
    static constexpr u32 menu_shutdown = 0x86c30c, menu_stack_top = 0x9f1e00;
    static constexpr xtr::ProgramImage::Pool race_low{0xf158, 0x3000};
    static constexpr xtr::ProgramImage::Pool race_fast{0x8dce38, 0x47000};

public:
    static constexpr u8 escape_key = XTR_SDL_ESCAPE;
    static constexpr u8 help_key = XTR_SDL_HELP;

    Frontend(const fs::path& program_path, const fs::path& assets, const fs::path& art,
             bool deterministic_replay, fs::path save_dir = {})
        : ram_(0xffffffff), runtime_(ram_, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}),
          art_(art), art_path_(art) {
        trace_contacts_ = deterministic_replay &&
            (std::getenv("XTR_TEST_COLLISION_TRACE") || std::getenv("XTR_TEST_WALL_TRACE"));
        trace_ai_ = deterministic_replay && std::getenv("XTR_TEST_AI_TRACE");
        trace_renderer_ = deterministic_replay && std::getenv("XTR_TEST_RENDER_TRACE");
        trace_standings_ = deterministic_replay && std::getenv("XTR_TEST_STANDINGS_TRACE");
        trace_translated_ = deterministic_replay && std::getenv("XTR_TEST_TRANSLATED_BLOCKS");
        trace_items_ = deterministic_replay && std::getenv("XTR_TEST_ITEMS");
        ram_.set_strict_unmapped(true);
        ram_.add_ram(0, 0x200000, RegionKind::Fast);
        ram_.add_ram(0x200000, 0x800000, RegionKind::Fast);
        ram_.add_ram(xtr::RaceAudio::mailbox, GuestMemory::kPageSize, RegionKind::Fast,
                     PERM_R | PERM_W, "XTR voice controls");
        const auto size = fs::file_size(program_path);
        if (!size || size > 0xa00000) throw std::runtime_error("Invalid FrontEnd program size");
        std::vector<u8> bytes(static_cast<std::size_t>(size));
        xtr::load_exact_file(program_path, bytes);
        const xtr::ProgramImage image(bytes);
        if (image.entry() != 0x86c008 || image.hunk_count() != 17)
            throw std::runtime_error("Expected the original XTR FrontEnd layout");
        image.install(ram_);
        services_ = std::make_unique<xtr::FrontendServices>(runtime_, assets, std::span<const u16>{},
            deterministic_replay ? std::optional<u32>{0x585452} : std::nullopt, std::move(save_dir));
        for (const auto& byte : xtr::frontend_loader_data)
            runtime_.write8(byte.address, byte.value);
        generated::install_blocks(runtime_.blocks());
        initialize_frontend();
        const auto race_path = program_path.parent_path() / "Race.xtrp";
        if (xtr::frontend_race_entry && fs::is_regular_file(race_path)) {
            const auto race_size = fs::file_size(race_path);
            if (!race_size || race_size > 0x80000) throw std::runtime_error("Invalid Race program size");
            race_bytes_.resize(static_cast<std::size_t>(race_size));
            xtr::load_exact_file(race_path, race_bytes_);
            race_image_.emplace(race_bytes_);
            if (race_image_->entry() != xtr::frontend_race_entry || race_image_->hunk_count() != 8)
                throw std::runtime_error("Race program does not use the compiled layout");
            constexpr std::array pools{race_low, race_fast};
            race_image_->require_pools(pools);
            // Keep this code range fixed even when different tracks allocate different data sizes.
            services_->reserve_fast_program(race_fast.base, race_fast.size);
        }
    }

    void tick(u8 controls) {
        XtrInputFrame input{};
        input.navigation = controls;
        input.port[1] = controls & 31u;
        tick(input);
    }

    void tick(const XtrInputFrame& input) {
        if (exited()) return;
        input_ = input;
        u8 controls = input.navigation;
        if (race_started_) {
            advance_race(static_cast<u8>(controls & ~help_key));
            return;
        }
        if (control_editor_.binding) {
            const auto* labels = track_memory(0x878184, XTR_CONTROL_KEYS);
            if (xtr_editor_bind(&control_editor_, controller_map(), &input_, labels)) {
                const auto foreground = cpu_;
                draw_menu_rows();
                cpu_ = foreground;
                if (!control_editor_.binding) awaiting_menu_confirm_release_ = true;
            }
            xtr_menu_tick_timers(menu_memory());
            return;
        }
        const bool course_menu = art_.scene() == xtr::FrontendArt::Scene::TrackPicker ||
                                 art_.scene() == xtr::FrontendArt::Scene::TrackPreview;
        const bool cancel_course_menu = course_menu && (controls & escape_key);
        const bool layout_course_menu = course_menu && (controls & help_key);
        controls &= 31;
        if (!(controls & 16)) awaiting_menu_confirm_release_ = false;
        else if (awaiting_menu_confirm_release_) controls &= ~16u;
        runtime_.write32(0x878b32, controls | (cancel_course_menu ? 1u << 10 : 0) |
                         (layout_course_menu ? 1u << 5 : 0));
        const auto* map = controller_map();
        auto player_controls = xtr_sample_frontend_players(map, &input_);
        // Keep the SDL menu shortcuts for solo play even after a driving
        // remap. In local multiplayer do not mirror a reassigned socket.
        const bool solo = runtime_.read16(XTR_DRIVER_SETTINGS + 0xa) == 1 &&
                          runtime_.read16(XTR_DRIVER_SETTINGS + 0xc) == 0;
        if (solo || map[0] == 1) player_controls |= controls;
        if (awaiting_menu_confirm_release_) player_controls &= ~16u;
        runtime_.write32(0x878b36, player_controls);
        // Same 50 Hz counters as the original FrontEnd interrupt.
        xtr_menu_tick_timers(menu_memory());
        step();
        for (unsigned limit = 500000; !tick_boundary(); --limit) {
            if (!limit) throw FatalError{"FrontEnd did not reach the next tick boundary", cpu_.pc};
            step();
        }
        if (exited()) shutdown();
    }

    void shutdown() {
        if (saved_on_exit_) return;
        saved_on_exit_ = true;
        xtr_autosave_setup(menu_memory(), write_setup, this);
        xtr_menu_theme_release(&theme_);
        xtr_music_stop(&race_music_);
    }

    void compose(xtr::Screen& screen) {
        if (race_started_) {
            if (!race_display_) race_display_.emplace(art_path_);
            race_display_->compose(screen, race_frame_, race_palette_, ram_);
            return;
        }
        XtrDriverGrid grid{};
        if (art_.scene() == xtr::FrontendArt::Scene::Driver) {
            const auto first = runtime_.read16(0x877aea);
            grid.count = runtime_.read16(0x877aec);
            if (first % 2 || grid.count > XTR_DRIVER_PADS || first / 2 + grid.count > XTR_DRIVER_COUNT)
                throw FatalError{"invalid original driver selection table", 0x877aea};
            for (unsigned i = 0; i < grid.count; ++i) {
                const unsigned driver = runtime_.read16(0x877af4 + first + 2 * i);
                if (driver >= XTR_DRIVER_COUNT) throw FatalError{"invalid original driver index", 0x877af4 + first + 2 * i};
                grid.players[i] = {driver, runtime_.read8(0x877b0c + first + i) != 0};
            }
        }
        art_.compose(screen, grid);
    }
    u32 callback() { return runtime_.read32(0x876890); }
    u32 menu() { return runtime_.read32(0x876a72); }
    u16 state() { return runtime_.read16(0x876894); }
    u64 blocks() const noexcept { return runtime_.stats().blocks_executed; }
    void write_translated_blocks(const fs::path& output) const {
        if (!trace_translated_) return;
        std::ofstream out(output / "translated-blocks.txt");
        for (const auto& [pc, count] : translated_blocks_)
            out << std::hex << pc << ' ' << std::dec << count << '\n';
        if (!out) throw std::runtime_error("Could not write XTR translated block trace");
    }
    u32 pc() const noexcept { return cpu_.pc; }
    bool race_started() const noexcept { return race_started_; }
    bool exited() const noexcept { return cpu_.pc == menu_shutdown; }
    bool race_paused() const { return race_started_ && ram_.peek16(0x8e151c) == 1; }
    unsigned race_frames() const noexcept { return race_frames_; }
    void report_race_probes() const {
        if (trace_contacts_) {
            std::printf("%u blocking wall contacts\n", wall_contacts_);
            std::printf("%u wall rebounds, %u stops or resets\n", wall_rebounds_, wall_stops_);
            std::printf("%u car-to-car contact dispatches\n", car_contacts_);
            std::printf("%u car-to-car speed transfers\n", car_impacts_);
            std::printf("%u airborne bounces, %u reflections, %u crashes\n",
                        air_bounces_, air_reflections_, air_crashes_);
            std::printf("%u close car crashes, %u contact spins\n", close_crashes_, contact_spins_);
            std::printf("%u prop value, %u solid, %u fade, %u spin, %u push dispatches\n",
                        track_contacts_[XTR_TRACK_VALUE], track_contacts_[XTR_TRACK_SOLID], track_contacts_[XTR_TRACK_FADE],
                        track_contacts_[XTR_TRACK_SPIN], track_contacts_[XTR_TRACK_PUSH]);
            std::printf("%u prop top glances, %u underside crashes\n", track_glances_, track_underside_crashes_);
        }
        if (trace_ai_)
            std::printf("%u computer driver gate advances, %u recoveries, %u item decisions\n",
                        ai_gate_advances_, ai_recoveries_, ai_items_);
        if (trace_renderer_)
            std::printf("%u backdrop clears, %u panorama draws (%u tall, %u dense), %u projected ground rows\n",
                        backdrop_clears_, panorama_draws_, tall_panoramas_, dense_panoramas_, ground_rows_);
        if (trace_renderer_)
            std::printf("%u car, %u effect and %u trackside scene entries\n",
                        scene_cars_, scene_effects_, scene_objects_);
        if (trace_renderer_)
            std::printf("%u chunky sprites drawn (%u mirrored)\n", sprites_drawn_, sprites_mirrored_);
        if (trace_standings_)
            std::printf("%u race standings updates\n", standings_updates_);
        if (trace_standings_)
            std::printf("%u forward gates, %u backward gates, %u laps, %u human finishes\n",
                        forward_gates_, backward_gates_, completed_laps_, human_finishes_);
        if (trace_standings_)
            std::printf("%u post-finish rollouts, %u primary and %u alternate result pages\n",
                        result_rollouts_, primary_results_, alternate_results_);
        if (trace_standings_)
            std::printf("%u Cup opponent presets, %u Cup grid reversals, %u Cup podium orders\n",
                        cup_presets_, cup_grid_reversals_, cup_podium_orders_);
        if (trace_standings_)
            std::printf("%u result exports, %u unfinished human drivers moved to the rear\n",
                        race_exports_, deferred_drivers_);
    }
    xtr::RaceAudio::Field mix_race_audio() { return race_audio_.mix(ram_, race_started_); }

    xtr::RaceAudio::Field mix_music() {
        static_assert(xtr::RaceAudio::sample_rate == XTR_MUSIC_RATE);
        xtr::RaceAudio::Field pcm;
        xtr_music_mix(race_started_ ? &race_music_ : &theme_.player, pcm.data(), pcm.size() / 2);
        return pcm;
    }

    void write_music_witness(std::ostream& out, unsigned field) {
        const auto& module = race_started_ ? race_music_ : theme_.player;
        out << field << ' ' << race_started_ << ' ' << module.playing << ' '
            << static_cast<std::int16_t>(ram_.peek16(module_choice)) << ' '
            << module.muted << ' ' << module.order << ' ' << module.row << ' '
            << module.tick << ' ' << module.tempo << ' ' << (race_started_ && race_paused()) << '\n';
        if (!out) throw std::runtime_error("Could not write XTR music-state capture");
    }

    void save_setup_witness(const fs::path& path) const {
        std::ofstream out(path);
        const auto current = ram_.peek32(0x876a72);
        out << current << ' ' << (current ? ram_.peek16(current + 0x16) : 0) << ' '
            << ram_.peek16(menu_preferences + 4) << ' ' << unsigned(ram_.peek8(menu_preferences + 0x10)) << ' '
            << ram_.peek16(0x876a7e) << ' ' << static_cast<std::int16_t>(ram_.peek16(module_choice)) << ' '
            << unsigned(ram_.peek8(menu_preferences + 8)) << ' ' << unsigned(ram_.peek8(menu_preferences + 9));
        for (unsigned i = 0; i < 3; ++i) out << ' ' << unsigned(ram_.peek8(menu_preferences + 0x6a + i));
        out << '\n';
        if (!out) throw std::runtime_error("Could not write XTR setup-state capture");
    }

    void save_controller_witness(const fs::path& path) const {
        std::ofstream out(path, std::ios::binary);
        const auto menu = ram_.peek32(0x876a72);
        const auto word = [&](u32 value) {
            for (int i = 24; i >= 0; i -= 8) out.put(static_cast<char>(value >> i));
        };
        word(menu);
        word(menu ? ram_.peek16(menu + 0x16) : 0);
        for (unsigned i = 0; i < XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS; ++i)
            out.put(static_cast<char>(ram_.peek8(XTR_BOOT_INPUT_MAP + i)));
        if (!out) throw std::runtime_error("Could not write XTR controller capture");
    }

    std::string course_name() const {
        std::string course;
        const u32 name = ram_.peek32(0x878556);
        if (name >= 0x200000 && name < 0xa00000 - 32) {
            for (unsigned i = 0; i < 32; ++i) {
                const auto ch = ram_.peek8(name + i);
                if (!ch || ch < 32 || ch >= 127 || ch == '"' || ch == '\\') break;
                course.push_back(static_cast<char>(ch));
            }
        }
        return course;
    }

    void write_crash_context(std::ostream& out) const {
        const auto course = course_name();
        out << "Course: " << (course.empty() ? "(none)" : course) << '\n'
            << "Engine class: " << ram_.peek16(0x8785f4) << "  Menu state: " << ram_.peek16(0x876894) << '\n'
            << "Guest PC: $" << std::hex << cpu_.pc << "  Previous block: $" << runtime_.last_block()
            << "  Last instruction: $" << runtime_.insn_pc() << '\n'
            << "A4: $" << cpu_.a[4] << "  A7: $" << cpu_.a[7]
            << "  Stack top: $" << ram_.peek32(cpu_.a[7]) << std::dec << '\n';
        if (!race_started_) return;
        out << "Race field: " << ram_.peek32(0x8e14b6) << "  Published frames: " << race_frames_ << '\n';
        const auto count = std::min<unsigned>(8, ram_.peek16(0x8e1422));
        for (unsigned i = 0; i < count; ++i) {
            const u32 car = 0x8e16da + i * 0xe2;
            out << "Car " << i + 1 << (ram_.peek16(car + 2) ? " human" : " CPU")
                << "  mode " << ram_.peek16(car + 4) << "  surface effect " << ram_.peek16(car + 0x34)
                << "  height " << static_cast<std::int16_t>(ram_.peek16(car + 6))
                << "  item " << static_cast<std::int16_t>(ram_.peek16(car + 0x2c))
                << "  position $" << std::hex << ram_.peek32(car + 0x6c)
                << ",$" << ram_.peek32(car + 0x70) << std::dec << '\n';
        }
    }

    void controller_probe(unsigned field) const {
        const auto course = course_name();
        constexpr u32 player = 0x8e16da;
        auto race_word = [&](u32 address) -> int {
            return race_started_ ? static_cast<std::int16_t>(ram_.peek16(address)) : 0;
        };
        auto position = [&](u32 address) -> std::int32_t {
            return race_started_ ? static_cast<std::int32_t>(ram_.peek32(address)) : 0;
        };
        const u32 record = ram_.peek32(0x878560);
        const unsigned best_record = record >= 0x878b3c && record <= 0x878b3c + 0x2600 - 38 ?
                                         ram_.peek16(record + 36) : 0;
        std::printf("{\"field\":%u,\"pc\":%u,\"race\":%u,\"frames\":%u,\"course\":\"%s\","
                    "\"track_ready\":%u,\"x\":%d,\"z\":%d,\"heading\":%d,\"lap\":%d,\"rank\":%d,"
                    "\"finished\":%d,\"countdown\":%d,\"countdown_ticks\":%d,"
                    "\"launch_mode\":%d,\"launch_latch\":%d,\"launch_timer\":%d,"
                    "\"best_lap\":%d,\"course_record\":%u,\"cup_place\":%u,\"menu_state\":%u",
                    field, cpu_.pc, unsigned(race_started_), race_frames_, course.c_str(),
                    unsigned(art_.scene() == xtr::FrontendArt::Scene::TrackPreview && ram_.peek32(0x87862a)),
                    position(player + 0x6c), position(player + 0x70), race_word(player + 0x8a),
                    race_word(player + 0xa2), race_word(player + 0xaa), race_word(player + 0xb2),
                    race_word(0x90ecc4), race_word(0x90ecc6), race_word(player + 4),
                    race_word(player + 6), race_word(player + 8), race_word(player + 0x9c), best_record, art_.cup_place(),
                    unsigned(ram_.peek16(0x876894)));
        if (trace_items_)
            std::printf(",\"item\":%d,\"item_state\":%d,\"item_timer\":%d,\"speed\":%d,\"item_effects\":%d",
                        race_word(player + 0x2c), race_word(player + 0x20),
                        race_word(player + 0x22), race_word(player + 0x64),
                        race_started_ ? race_word(0x903558) + 1 : 0);
        if (cpu_.pc == 0x87156e) {
            const auto driver = ram_.peek32(XTR_GARAGE_DRIVER);
            std::printf(",\"garage_seat\":%u,\"garage_cash\":%u,\"garage_points\":%u,\"garage_option\":%u,"
                        "\"garage_upgrades\":[%u,%u,%u,%u,%u]",
                        unsigned(ram_.peek16(XTR_GARAGE_SEAT)), ram_.peek32(driver + 8),
                        unsigned(ram_.peek16(driver + 6)), unsigned(ram_.peek16(XTR_GARAGE_MENU + 0x16)),
                        unsigned(ram_.peek16(driver + 0xe)), unsigned(ram_.peek16(driver + 0x10)),
                        unsigned(ram_.peek16(driver + 0x12)), unsigned(ram_.peek16(driver + 0x14)),
                        unsigned(ram_.peek16(driver + 0x16)));
        }
        std::puts("}");
        std::fflush(stdout);
    }

    void save_race_frame(const fs::path& path) const {
        if (race_frame_.empty()) return;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(race_frame_.data()), race_frame_.size());
        if (!out) throw std::runtime_error("Could not write native Race frame " + path.string());
    }

    void save_race_telemetry(const fs::path& path) const {
        if (!race_started_) return;
        constexpr u32 player = 0x8e16da;
        std::ofstream out(path);
        out << "{\"frames\":" << race_frames_
            << ",\"engine_class\":" << ram_.peek16(0x8785f4)
            << ",\"x\":" << static_cast<std::int32_t>(ram_.peek32(player + 0x6c))
            << ",\"z\":" << static_cast<std::int32_t>(ram_.peek32(player + 0x70))
            << ",\"lap\":" << ram_.peek16(player + 0xa2)
            << ",\"rank\":" << ram_.peek16(player + 0xaa)
            << ",\"time\":" << static_cast<std::int16_t>(ram_.peek16(player + 0x9a))
            << ",\"paused\":" << (race_paused() ? "true" : "false")
            << ",\"option\":" << ram_.peek16(0x90cee6)
            << ",\"countdown\":" << static_cast<std::int16_t>(ram_.peek16(0x90ecc4));
        if (std::getenv("XTR_TEST_PAUSE_TRACE")) {
            out << ",\"page\":" << ram_.peek16(xtr::pause::page)
                << ",\"camera_height\":" << ram_.peek16(0x8e1436)
                << ",\"horizon\":" << ram_.peek16(0x8e1438)
                << ",\"frame_cap\":" << ram_.peek16(0x8e14b4)
                << ",\"panorama\":" << static_cast<std::int16_t>(ram_.peek16(0x8e143a))
                << ",\"dust\":" << static_cast<std::int16_t>(ram_.peek16(0x8dfa70))
                << ",\"lap_times\":" << static_cast<std::int16_t>(ram_.peek16(xtr::pause::lap_times));
        }
        out << "}\n";
        if (!out) throw std::runtime_error("Could not write native Race telemetry " + path.string());
    }

    void save_track_witness(const fs::path& path) {
        if (art_.scene() != xtr::FrontendArt::Scene::TrackPreview) return;
        const auto track = runtime_.read32(0x87862a); // preferences + $38
        if (!track) return;
        const auto size = u32(runtime_.read16(track)) * runtime_.read16(track + 2);
        if (!size || size > 0x40000) throw FatalError{"invalid track dimensions", track};
        const auto tiles = runtime_.read32(track + 0x5c);
        const auto surface = runtime_.read32(track + 0x64);
        if (!tiles || !surface) throw FatalError{"missing track map data", track};
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            std::vector<u8> bytes(length);
            for (u32 i = 0; i < length; ++i) bytes[i] = runtime_.read8(address + i);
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
            const auto wall_grid = runtime_.read32(track + 0x60);
            if (!wall_grid) throw FatalError{"missing track wall grid", track};
            save(wall_grid, XTR_TRACK_WALL_GRID_BYTES);
            save(track + 0xca, 0x48); // Shape, variant and animated shape lists.
            const auto objects = runtime_.read16(track + 0xbe);
            const auto prototypes = runtime_.read16(track + 0xc0);
            if (objects) save(runtime_.read32(track + 0xc2), 16u * objects);
            if (prototypes) save(runtime_.read32(track + 0xc6), 36u * prototypes);
        }
        if (!out) throw std::runtime_error("Could not write native track witness " + path.string());
    }

    void save_tile_witness(const fs::path& path) {
        const auto track = runtime_.read32(0x8e1fa2);
        const auto margin = runtime_.read32(xtr::FrontendServices::racing_library + 0x51c);
        std::ofstream out(path, std::ios::binary);
        const auto save = [&](u32 address, u32 length) {
            out.write(reinterpret_cast<const char*>(track_memory(address, length)), length);
        };
        save(track + 0x112, 4);
        save(track + 0x152, 7 * 4);
        save(runtime_.read32(track + 0x6c), XTR_TRACK_TILE_LOOKUP_BYTES);
        save(runtime_.read32(track + 0x5c) - margin / 2, XTR_TRACK_TILE_COUNT * 4 + margin);
        for (unsigned slot = 0; slot < 7; ++slot)
            if (const auto bank = runtime_.read32(track + 0x152 + slot * 4))
                save(bank, XTR_TRACK_TILE_BANK_BYTES);
        if (!out) throw std::runtime_error("Could not write native tile witness " + path.string());
    }

    void save_sound_bank_witness(const fs::path& path) {
        const auto track = runtime_.read32(0x8e1fa2);
        const auto body_size = runtime_.read32(track + 0x1ca);
        const auto table_size = runtime_.read32(track + 0x1ce);
        if (!body_size || !table_size)
            throw FatalError{"missing live XTR sound bank", track};
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(track_memory(runtime_.read32(track + 0x14e), table_size)),
                  table_size);
        out.write(reinterpret_cast<const char*>(track_memory(runtime_.read32(track + 0x14a), body_size)),
                  body_size);
        if (!out) throw std::runtime_error("Could not write native sound bank witness " + path.string());
    }

    void save_projection_witness(const fs::path& path) {
        const auto horizon = runtime_.read16(0x8e1438);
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
            save(runtime_.read32(bank) - 8, 8);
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
        const auto track = runtime_.read32(0x8e1fa2);
        const auto objects = runtime_.read16(track + 0xbe);
        if (objects) save(runtime_.read32(track + 0xc2), 16u * objects);
        save(0x8dcec2, XTR_RACE_HEAP_BYTES); // Original Race allocation registry.
        save(0x8dd1e2, 4); // Registry's wrapping address sum.
        save(0x902224, 0x2c); // Rotating raster banks and scratch allocations.
        const bool wide = runtime_.read16(0x8e144c) != 0;
        const bool swapped = wide && (runtime_.read16(0x8e143e) & 0x8000u);
        for (unsigned i = 0; i < 10; ++i) {
            if (!wide && i >= 6 && i < 9) continue;
            const auto address = runtime_.read32(0x902224 + i * 4u);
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
        save(runtime_.read32(0x8e1450), 0x1f40); // Retained display scratch.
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
        const auto course = runtime_.read32(0x8e1fa2);
        const auto ranges = runtime_.read16(course + 0xa4);
        for (unsigned i = 0; i < ranges; ++i)
            save(runtime_.read32(course + 0x84 + 4u * i), runtime_.read32(course + 0x17a + 4u * i));
        if (!out) throw std::runtime_error("Could not write XTR field witness " + path.string());
    }

    void save_race_palette_witness(const fs::path& path) {
        std::ofstream out(path, std::ios::binary);
        for (const auto colour : race_palette_) {
            const char rgb[]{static_cast<char>(colour >> 16), static_cast<char>(colour >> 8), static_cast<char>(colour)};
            out.write(rgb, sizeof rgb);
        }
        if (!out) throw std::runtime_error("Could not write XTR palette witness " + path.string());
    }

    void save_race_object_witnesses(const fs::path& output, unsigned field) {
        const auto course = runtime_.read32(0x8e1fa2);
        const auto count = runtime_.read16(course + 0xc0);
        const auto name = std::to_string(field) + ".bin";
        std::ofstream prototypes(output / ("prototypes-" + name), std::ios::binary);
        std::ofstream shapes(output / ("shapes-" + name), std::ios::binary);
        if (count) {
            const auto bytes = count * XTR_COURSE_PROTOTYPE_BYTES;
            prototypes.write(reinterpret_cast<const char*>(track_memory(runtime_.read32(course + 0xc6), bytes)), bytes);
        }
        for (unsigned i = 0; i < 6; ++i) {
            const auto sprite = runtime_.read32(course + 0xfa + 4u * i);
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
            const auto shape = runtime_.read32(alias);
            if (shape) save(shape, XTR_COURSE_SHAPE_HEADER_BYTES); // Two shared pickup sprite clocks.
        }
        save(0x902372, XTR_DUST_CARS * XTR_DUST_BANK_BYTES);
        if (!out) throw std::runtime_error("Could not write XTR race effects witness " + path.string());
    }

private:
    XtrMenuMemory menu_memory() {
        return {this, [](void* context, u32 address, u32 bytes) {
            return static_cast<Frontend*>(context)->track_memory(address, bytes);
        }};
    }

    static u16 boot_entropy(void* context) {
        return static_cast<Frontend*>(context)->services_->frontend_entropy();
    }

    static bool boot_setting(void* context, const char* name, u8* destination, u32 bytes) {
        return static_cast<Frontend*>(context)->services_->read_startup_setting(name, destination, bytes);
    }

    static bool write_setup(void* context, const char* name, const u8* bytes, u32 size) {
        return static_cast<Frontend*>(context)->services_->write_setup_file(name, bytes, size);
    }

    void initialize_frontend() {
        cpu_.set_sr(0x2000);
        cpu_.a[7] = menu_stack_top;
        cpu_.pc = dispatcher;
        runtime_.write32(0x8785ec, menu_stack_top);
        runtime_.write32(0x87b770, menu_stack_top);
        runtime_.write32(0x8785d8, xtr::FrontendServices::exec_base);
        runtime_.write32(0x8785d0, xtr::FrontendServices::racing_library);
        runtime_.write8(0x87645e, 0); // No removable-media requester.
        if (!apply_menu_race_service(XTR_MENU_ALLOCATE_DISPLAY))
            throw FatalError{"not enough XTR FrontEnd compatibility memory", menu_display_buffer};
        const auto memory = menu_memory();
        xtr_default_preferences(memory, boot_entropy, this);
        xtr_load_preferences(memory, boot_setting, boot_entropy, this);
        load_frontend_catalog();
        if (!xtr_build_competition_menus(memory))
            throw FatalError{"XTR competition menu exceeds its catalogue", XTR_CATALOG_BASE};
        xtr_install_menu_art_ids(memory);
        xtr_clear_menu_input(memory);
        xtr_request_first_title(memory);
        cpu_.a[6] = 0xdff000; // Compatibility token for remaining callers.
        push_ram32_68020(runtime_, cpu_, menu_shutdown);
    }

    void load_frontend_catalog() {
        auto* table = track_memory(XTR_CATALOG_BASE, XTR_CATALOG_BYTES);
        const auto season = services_->read_data_asset("Misc/Season", cpu_.pc);
        if (!xtr_catalog_season(table, {season.data(), season.size()}))
            throw FatalError{"invalid XTR Cup and Season catalogue (Misc/Season)", cpu_.pc};
        const auto cars = services_->read_data_asset("Misc/CarTypes", cpu_.pc);
        if (!xtr_catalog_cars(table, {cars.data(), cars.size()}))
            throw FatalError{"invalid XTR car presets (Misc/CarTypes)", cpu_.pc};
        const auto modules = services_->read_data_asset("Misc/Modules", cpu_.pc);
        xtr_catalog_modules(table, {modules.data(), modules.size()});

        cpu_.a[0] = XTR_CATALOG_BASE + XTR_CATALOG_SOUND_SETS;
        cpu_.a[1] = XTR_CATALOG_BASE + 0x44; // Original Sounds/#?.Sfx filter.
        cpu_.d[0] = 32;
        call(0x9fb25a);
        runtime_.write16(XTR_CATALOG_BASE + XTR_CATALOG_SOUND_COUNT, static_cast<u16>(cpu_.d[0]));
    }

    bool suppress_menu_theme() {
        return runtime_.read8(0x876598) != 0; // Original low-memory suppression.
    }

    void request_menu_theme() {
        if (theme_.asset) {
            sem::logic_flags32(cpu_, 1);
            return;
        }
        if (theme_bytes_.empty())
            theme_bytes_ = services_->read_data_asset("Modules/Mod.Theme", 0x86d246);
        call(0x86c674);
        if (!xtr_menu_theme_request(&theme_, theme_bytes_.data(), theme_bytes_.size(), suppress_menu_theme()))
            throw FatalError{"invalid XTR FrontEnd theme", 0x86d246};
        sem::logic_flags32(cpu_, 1);
    }

    void restart_menu_theme() {
        if (!xtr_menu_theme_restart(&theme_, suppress_menu_theme()))
            throw FatalError{"invalid XTR FrontEnd theme restart", 0x87452e};
    }

    void open_title_screen() {
        art_.background(xtr::FrontendArt::Scene::Title);
        call(0x86c674);
        request_menu_theme();
        xtr_begin_title_screen(menu_memory());
    }

    void update_title_screen() {
        if (runtime_.read8(0x8773f2)) xtr_finish_title_screen(menu_memory());
        else {
            tick_title_credits();
            xtr::poll_menu_fire(cpu_, menu_memory(), XTR_MENU_TITLE_FIRE);
        }
    }

    void open_main_menu() {
        art_.background(xtr::FrontendArt::Scene::Menu);
        call(0x86c674);
        request_menu_theme();
        restart_menu_theme();
        cpu_.a[0] = 0x876a80;
        call(0x86e486);
        xtr_reset_menu_key_sequences(menu_memory());
        sem::logic_flags8(cpu_, 0);
        xtr_main_menu_ready(menu_memory());
    }

    void dispatch_menu_input() {
        const auto action = xtr::poll_menu(cpu_, menu_memory());
        constexpr std::array<u32, 6> handlers{0, xtr::menu_up_entry, xtr::menu_down_entry,
                                             0x86e586, 0x86e57c, 0x86e590};
        constexpr std::array<u32, 6> returns{0, 0x86e344, 0x86e35a, 0x86e370, 0x86e386, 0x86e3aa};
        if (action == XTR_MENU_IDLE) {
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
        } else {
            push_ram32_68020(runtime_, cpu_, returns[action]);
            cpu_.pc = handlers[action];
        }
    }

    void activate_menu_option() {
        const auto entry = cpu_.pc;
        const u16 direction = entry == 0x86e586 ? 0xffff : entry == 0x86e57c ? 1 : 0;
        if (entry != 0x86e598) sem::logic_flags16(cpu_, direction);
        const auto option = xtr_menu_option(menu_memory(), entry != 0x86e598, direction);
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | option.selected;
        cpu_.a[0] = option.callback;
        if (option.menu == 0x876a80 && !option.adjustment) {
            // Already a direct SDL button draw. It consumes only row and style.
            if (!art_.buttons(option.selected, 2))
                throw FatalError{"unsupported selected FrontEnd button", option.menu};
        }
        cpu_.d[0] = option.callback;
        sem::logic_flags32(cpu_, option.callback);
        if (option.callback) {
            push_ram32_68020(runtime_, cpu_, 0x86e5dc);
            cpu_.pc = option.callback;
        } else {
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
        }
    }

    void measure_menu_text() {
        if (!xtr::measure_menu_text(cpu_, menu_memory()))
            throw FatalError{"unterminated FrontEnd text", cpu_.a[0]};
    }

    void print_menu_text() {
        const auto glyph = [](void* context, u8 ch, u16 column, u16 row, u32 style) {
            return static_cast<xtr::FrontendArt*>(context)->glyph(ch, column, row, style);
        };
        if (!xtr::print_menu_text(cpu_, menu_memory(), glyph, &art_))
            throw FatalError{"unsupported FrontEnd text layout", cpu_.a[0]};
    }

    void print_preview_line(XtrPreviewLine line) {
        cpu_.a[0] = line.text;
        if (line.centered) measure_menu_text();
        else cpu_.d[0] = line.column;
        cpu_.d[1] = line.row;
        cpu_.d[2] = line.style;
        print_menu_text();
    }

    static void paint_preview_line(void* context, XtrPreviewLine line) {
        static_cast<Frontend*>(context)->print_preview_line(line);
    }

    void show_course_layout() {
        xtr_preview_layout_name(menu_memory());
        const bool loaded = art_.preview_layout(services_->track_resource_name(XTR_PREVIEW_LAYOUT_NAME));
        runtime_.write8(0x877b76, loaded ? 0xff : 0);
    }

    void print_preview_record() {
        const auto memory = menu_memory();
        XtrPreviewRecord lap;
        if (!xtr_preview_lap_record(memory, &lap, paint_preview_line, this)) {
            cpu_.a[0] = 0x8785f2;
            sem::logic_flags16(cpu_, 0);
            return;
        }
        cpu_.a[4] = lap.record;
        cpu_.d[4] = lap.minutes;
    }

    void open_preview_course() {
        const auto open = [&] {
            cpu_.a[0] = runtime_.read32(XTR_PREVIEW_COURSE);
            cpu_.d[0] = 10;
            cpu_.d[1] = 0;
            cpu_.a[6] = runtime_.read32(0x8785d0);
            call(cpu_.a[6] - 0x1e);
            runtime_.write32(XTR_PREVIEW_COURSE_DESCRIPTOR, cpu_.d[0]);
            return cpu_.d[0] != 0;
        };
        if (!open()) {
            call(0x86d3f8); // Preserve the original retry before publishing a load failure.
            if (!open()) runtime_.write8(XTR_PREVIEW_CANCELLED, 0xff);
            call(0x86d4f6);
        }
        call(0x86c674);
    }

    void open_course_preview() {
        const auto memory = menu_memory();
        xtr_preview_world_name(memory);
        if (runtime_.read8(0x87863c)) {
            // Original link services are outside the hosted single-machine routes.
            call(0x86d6fe);
            call(0x86d8c4);
        }
        art_.background(xtr::FrontendArt::Scene::TrackPreview);
        awaiting_menu_confirm_release_ |= (runtime_.read32(0x878b32) & 16) != 0;
        const bool world = art_.preview_world(services_->track_resource_name(XTR_PREVIEW_WORLD_NAME));
        call(0x86c674);
        XtrPreviewLine lines[2];
        for (unsigned i = 0, count = xtr_preview_header(memory, lines); i < count; ++i)
            print_preview_line(lines[i]);
        print_preview_record();
        xtr_preview_activate(memory, world);
        for (unsigned i = 0, count = xtr_preview_missing_graphics(memory, lines); i < count; ++i)
            print_preview_line(lines[i]);
        open_preview_course();
    }

    void close_course_preview() {
        xtr_preview_leave(menu_memory());
        sem::logic_flags32(cpu_, 0);
        call(0x86c674);
    }

    void tick_course_preview() {
        if (runtime_.read8(XTR_PREVIEW_FINISHED)) {
            close_course_preview();
            return;
        }
        const auto descriptor = runtime_.read32(XTR_PREVIEW_COURSE_DESCRIPTOR);
        XtrPreviewLine lines[3];
        for (unsigned i = 0, count = xtr_preview_prompt(descriptor != 0, lines); i < count; ++i)
            print_preview_line(lines[i]);
        const auto poll = xtr_preview_poll(menu_memory());
        if (poll == XTR_PREVIEW_CANCEL) {
            if (descriptor) {
                cpu_.a[0] = descriptor;
                cpu_.a[6] = runtime_.read32(0x8785d0);
                call(cpu_.a[6] - 0x24);
            }
            call(0x86c674);
        } else if (poll == XTR_PREVIEW_LAYOUT) {
            show_course_layout();
        }
        cpu_.d[0] = descriptor ? 0 : 1;
        sem::logic_flags32(cpu_, cpu_.d[0]);
    }

    void center_menu_rows() {
        cpu_.d[0] = sem::lsr<32>(cpu_, 32u - cpu_.d[0], 1);
        runtime_.write16(XTR_MENU_TEXT_ROW, static_cast<u16>(cpu_.d[0]));
        sem::logic_flags16(cpu_, cpu_.d[0]);
    }

    void draw_menu_rows() {
        if (menu() == control_menu) art_.clear_text();
        const auto memory = menu_memory();
        const auto low_word = [&](unsigned d, u16 value) {
            cpu_.d[d] = (cpu_.d[d] & 0xffff0000u) | value;
            sem::logic_flags16(cpu_, value);
        };
        const auto label_input = [&](XtrStyledText label) {
            cpu_.a[0] = label.text;
            cpu_.d[2] = label.style;
            sem::logic_flags8(cpu_, label.style);
        };
        cpu_.a[1] = menu();
        auto layout = xtr_menu_layout(memory, cpu_.a[1]);
        cpu_.d[0] = layout.heading;
        sem::logic_flags32(cpu_, layout.heading);
        if (layout.heading) {
            label_input(xtr_menu_styled_text(memory, layout.heading));
            measure_menu_text();
            cpu_.d[1] = 9;
            print_menu_text();
        }
        if (!layout.count) throw FatalError{"FrontEnd menu has no rows", cpu_.a[1]};
        cpu_.a[2] = layout.labels;
        cpu_.a[3] = layout.values;
        low_word(7, static_cast<u16>(sem::sub<16>(cpu_, layout.count, 1)));
        low_word(0, layout.row);
        runtime_.write16(XTR_MENU_TEXT_ROW, layout.row);
        low_word(1, layout.flags);
        if (layout.flags & 4) {
            cpu_.d[0] = layout.count;
            center_menu_rows();
        }

        for (unsigned i = 0; i <= UINT16_MAX; ++i) {
            layout = xtr_menu_layout(memory, cpu_.a[1]);
            label_input(xtr_menu_styled_text(memory, runtime_.read32(cpu_.a[2])));
            cpu_.a[2] += 4;
            runtime_.write8(XTR_MENU_LABEL_STYLE, static_cast<u8>(cpu_.d[2]));
            low_word(1, layout.flags);
            if (layout.flags & 1) measure_menu_text();
            else low_word(0, layout.column);
            low_word(1, runtime_.read16(XTR_MENU_TEXT_ROW));
            print_menu_text();
            cpu_.d[0] = cpu_.a[3];
            sem::logic_flags32(cpu_, cpu_.d[0]);
            if (cpu_.a[3]) {
                const auto value = runtime_.read32(cpu_.a[3]);
                cpu_.a[3] += 4;
                cpu_.d[0] = value;
                sem::logic_flags32(cpu_, value);
                if (value && !(value & 0x80000000u)) {
                    cpu_.a[0] = value;
                    low_word(0, layout.value_column);
                    low_word(1, runtime_.read16(XTR_MENU_TEXT_ROW));
                    call(value);
                    cpu_.a[0] = xtr_menu_styled_text(memory, cpu_.a[0]).text;
                    cpu_.d[2] = runtime_.read8(XTR_MENU_LABEL_STYLE);
                    print_menu_text();
                }
            }
            const auto row = sem::add<16>(cpu_, runtime_.read16(XTR_MENU_TEXT_ROW), 1);
            runtime_.write16(XTR_MENU_TEXT_ROW, row);
            const auto next = static_cast<u16>(cpu_.d[7] - 1u);
            cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | next;
            if (next == 0xffffu) break;
            if (i == UINT16_MAX) throw FatalError{"invalid FrontEnd menu row loop", cpu_.a[1]};
        }

        constexpr u32 main_menu = 0x876a80;
        sem::cmp<32>(cpu_, menu(), main_menu);
        if (cpu_.z) {
            if (!art_.buttons(runtime_.read16(main_menu + 0x16), 1))
                throw FatalError{"unsupported FrontEnd button", main_menu};
            sem::logic_flags32(cpu_, 1);
        }
        if (menu() == control_menu) draw_control_bindings();
    }

    static constexpr u32 control_menu = 0x877e30;

    u8* controller_map() {
        return track_memory(XTR_BOOT_INPUT_MAP, XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS);
    }

    void update_control_selection() {
        const u32 address = XTR_BOOT_INPUT_MAP + XTR_CONTROL_BYTES * control_editor_.player;
        runtime_.write16(0x877ee4, control_editor_.player);
        runtime_.write32(0x877ee6, address);
        runtime_.write8(0x877f72, runtime_.read8(address) >= XTR_CONTROL_KEYBOARD ? 1 : 0);
    }

    void draw_control_bindings() {
        static constexpr u32 labels[] = {0x878041, 0x87804d, 0x878054, 0x878060, 0x87806d};
        const auto* record = controller_map() + XTR_CONTROL_BYTES * control_editor_.player;
        art_.control_icon(xtr_editor_icon(record));
        for (unsigned i = 0; i < XTR_CONTROL_ACTIONS; ++i)
            print_preview_line({labels[i], 0, static_cast<u16>(9 + i), 3});

        if (record[0] == XTR_CONTROL_KEYBOARD) {
            for (unsigned i = 0; i < XTR_CONTROL_ACTIONS; ++i) {
                const auto key = record[4 + i];
                const auto row = static_cast<u16>(9 + i);
                if (!key) {
                    if (!control_editor_.binding) print_preview_line({0x878176, 13, row, 4});
                    continue;
                }
                if (key >= XTR_CONTROL_KEYS) continue;
                const auto name = runtime_.read8(0x878184 + key);
                if (name < 0x80) art_.glyph(name, 13, row, 4);
                else if (name != 0xff) print_preview_line({runtime_.read32(0x8781f4 + 4u * (254u - name)), 13, row, 4});
            }
        } else {
            const u32 names = record[1] == 2 ? 0x877ebc : 0x877ea4;
            for (unsigned b = 0; b < XTR_CONTROL_ASSIGNMENTS; ++b) {
                const auto action = record[4 + b];
                if (!action) continue;
                const auto row = action == 1 ? 9u : action == 2 ? 10u : action == 4 ? 11u : action == 8 ? 12u : 13u;
                print_preview_line({runtime_.read32(names + 4u * b), 13, static_cast<u16>(row), 4});
            }
        }
    }

    void change_control_option(u32 entry) {
        const auto step = static_cast<std::int16_t>(runtime_.read16(0x876a76));
        auto* map = controller_map();
        switch (entry) {
        case 0x86ea84:
            if (step) break;
            control_editor_ = {};
            update_control_selection();
            cpu_.a[0] = control_menu;
            call(xtr::menu_open_entry);
            break;
        case 0x871b90: xtr_editor_player(&control_editor_, step); update_control_selection(); break;
        case 0x871bee:
            xtr_editor_device(&control_editor_, map, step, runtime_.read8(menu_preferences + 0x6a) != 0);
            update_control_selection();
            break;
        case 0x871d42: xtr_editor_type(&control_editor_, map, step); break;
        case 0x871db0: case 0x871dd0:
            xtr_editor_flag(&control_editor_, map, entry == 0x871db0 ? 2 : 3, step);
            break;
        case 0x871df0:
            if (!step) xtr_editor_begin(&control_editor_, map);
            break;
        case 0x871e02:
            if (!step) {
                art_.clear_control_icon();
                cpu_.a[0] = 0x876b84;
                call(xtr::menu_open_entry);
            }
            break;
        }
    }

    void control_caption(u32 entry) {
        const auto* record = controller_map() + XTR_CONTROL_BYTES * control_editor_.player;
        switch (entry) {
        case 0x871e1e: cpu_.a[0] = 0x877fb5 + 3u * control_editor_.player; break;
        case 0x871e42: cpu_.a[0] = 0x877fc1 + 12u * record[0]; break;
        case 0x871e64: cpu_.a[0] = 0x877ffd + 14u * record[1]; break;
        case 0x871e88: cpu_.a[0] = 0x878027 + (record[2] ? 5u : 0u); break;
        case 0x871eac: cpu_.a[0] = 0x878031 + (record[3] ? 8u : 0u); break;
        }
    }

    void tick_title_credits() {
        const auto countdown = runtime_.read16(XTR_MENU_CREDIT_DELAY);
        sem::logic_flags16(cpu_, countdown);
        if (countdown) return;
        art_.clear_text();
        runtime_.write32(0x876418, 0xb298);
        sem::logic_flags32(cpu_, 0xb298);
        const auto memory = menu_memory();
        for (unsigned i = 0; i <= UINT16_MAX; ++i) {
            const auto credit = xtr_menu_credit_next(memory);
            if (credit.stage != XTR_CREDIT_TEXT) {
                cpu_.a[0] = credit.next_script;
                cpu_.d[0] = 0;
                if (credit.stage == XTR_CREDIT_DELAY) sem::logic_flags32(cpu_, credit.next_script);
                else sem::logic_flags16(cpu_, 0);
                return;
            }
            cpu_.a[0] = credit.line.text;
            cpu_.d[2] = credit.line.style;
            measure_menu_text();
            const auto row = runtime_.read16(XTR_MENU_CREDIT_ROW);
            cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | row;
            print_menu_text();
            runtime_.write16(XTR_MENU_CREDIT_ROW, sem::add<16>(cpu_, row, 1));
        }
        throw FatalError{"unterminated FrontEnd credit page", cpu_.a[0]};
    }

    bool tick_boundary() const noexcept {
        // The driver and preview callbacks originally wait in tight loops
        // while a physical VBlank interrupt refreshes their control words.
        return exited() || cpu_.pc == dispatcher || xtr::driver_menu_yield(cpu_.pc) || cpu_.pc == 0x87070c ||
               cpu_.pc == 0x8730ea || cpu_.pc == 0x873c08 || cpu_.pc == 0x8736e2 || cpu_.pc == 0x873ce0 ||
               cpu_.pc == 0x87156e || // Season garage control loop.
               cpu_.pc == 0x8742b2 || // Race launch error acknowledgement.
               cpu_.pc == 0x873284 || // Lap record name input.
               (race_started_ && cpu_.pc == xtr::frontend_race_start_stop);
    }

    void begin_race() {
        if (!race_image_)
            throw FatalError{"No compatible cold Race program staged beside FrontEnd.xtrp", cpu_.pc};
        services_->reserve_low_program(race_low.base, race_low.size);
        race_image_->install(ram_);
        race_audio_.install(runtime_);
        // Recreate the RunSeg return frame, retaining the live menu call
        // context. Race gets its parameters from the shared library, not
        // from a register snapshot or a different game's RAM.
        for (int i = 6; i >= 0; --i) runtime_.push32(cpu_, cpu_.a[i]);
        for (int i = 7; i >= 0; --i) runtime_.push32(cpu_, cpu_.d[i]);
        cpu_.d[4] = race_low.base;
        cpu_.d[5] = race_fast.base;
        cpu_.d[6] = race_fast.size;
        cpu_.d[7] = race_low.size;
        for (int i = 7; i >= 4; --i) runtime_.push32(cpu_, cpu_.d[i]);
        cpu_.a[0] = race_fast.base;
        cpu_.a[6] = xtr::FrontendServices::exec_base;
        runtime_.push32(cpu_, 0x9fb3d4);
        cpu_.pc = race_image_->entry();
        race_started_ = true;
        awaiting_race_release_ = true;
        for (unsigned limit = 18000000; race_started_ && cpu_.pc != xtr::frontend_race_start_stop; --limit) {
            if (!limit) throw FatalError{"XTR race did not start or return", cpu_.pc};
            step();
        }
        if (cpu_.pc == xtr::race_publish) acquire_race_frame();
    }

    void clear_race_keyboard() {
        std::fill_n(track_memory(0x8dd8d6, 18), 18, 0);
        sem::logic_flags32(cpu_, 0);
    }

    bool prepare_race_course() {
        // The cold native image starts with the saved device base at
        // zero. The original probe is a stable mirror read in this ABI.
        runtime_.write8(0x8dd1e6, static_cast<u8>(runtime_.read16(cpu_.a[6] + 0x7c)));
        clear_race_keyboard();
        cpu_.a[1] = 0x8e1f76;
        cpu_.d[0] = 0;
        call(0x9fb956); // The same native shared-library service as the menu.
        const auto library = cpu_.a[6] = cpu_.d[0];
        runtime_.write32(0x8e1f72, library);
        const auto settings = runtime_.read32(library + 0x364);
        runtime_.write32(0x8e1f60, settings);
        const bool loaded = load_course_tiles(library);
        cpu_.d[0] = loaded;
        if (!loaded) {
            cpu_.a[0] = settings;
            runtime_.write16(settings + 0x60, 4);
        }
        sem::logic_flags32(cpu_, cpu_.d[0]);
        return loaded;
    }

    void enter_race_display() {
        runtime_.write32(0x8dd222, 0);
        runtime_.write32(0x8dd238, 0);
        runtime_.write16(0x8dce9a, 1);
        cpu_.d[0] = cpu_.d[1] = 0;
        cpu_.a[1] = 0x8dd226;
        cpu_.a[6] = 0xdff000;
        sem::logic_flags16(cpu_, 1);
    }

    void arm_race_display() {
        constexpr u32 list = 0x91fa3e;
        const auto base = runtime_.read32(0xf1b8);
        runtime_.write32(0x8dd23c, list);
        runtime_.write32(0x8dd240, base);
        runtime_.write32(0x8dd244, XTR_RACE_LEGACY_PLANE_BYTES);
        runtime_.write32(0x8dd248, XTR_RACE_LEGACY_PLANES);
        std::array<u32, XTR_RACE_LEGACY_PLANES> planes;
        xtr_race_legacy_plane_addresses(base, planes.data());
        for (unsigned i = 0; i < planes.size(); ++i) {
            runtime_.write16(list + 8u * i + 2, static_cast<u16>(planes[i] >> 16));
            runtime_.write16(list + 8u * i + 6, static_cast<u16>(planes[i]));
        }
        runtime_.write16(0x8e14a4, 0);
        runtime_.write32(0x8dce92, 0x11758);
        cpu_.a[6] = 0xdff000;
        cpu_.x = planes.back() + XTR_RACE_LEGACY_PLANE_BYTES < planes.back();
        sem::logic_flags32(cpu_, 0x11758);
    }

    void stop_race_module() {
        const auto active = runtime_.read8(0x920302);
        sem::logic_flags8(cpu_, active);
        if (active) {
            cpu_.a[6] = 0xdff000;
            runtime_.write8(0x920302, 0);
            xtr_music_stop(&race_music_);
        }
    }

    void apply_sound_transport(const XtrRaceSoundTransport& state, unsigned voices) {
        runtime_.write8(0x920300, state.flags);
        const auto muted = runtime_.read8(0x9217d1);
        runtime_.write8(0x9217d1, (muted & ~voices) | (state.music_mute & voices));
        for (unsigned i = 0; i < 4; ++i)
            if (voices & (1u << i)) runtime_.write8(0x9202b2 + 8u * i, state.sfx_voice[i]);
    }

    void prepare_race_sound() {
        const auto state = xtr_prepare_race_sound(cpu_.d[1], static_cast<u8>(cpu_.d[0]),
                                                  static_cast<std::int16_t>(runtime_.read16(0x8e141c)));
        xtr_music_stop(&race_music_);
        runtime_.write32(0x920304, cpu_.a[0]);
        runtime_.write8(0x9202b1, static_cast<u8>(cpu_.d[2]));
        runtime_.write32(0x9217de, state.module);
        runtime_.write8(0x920301, 0);
        runtime_.write16(0x9202fc, 0);
        runtime_.write16(0x9202fe, 0);
        apply_sound_transport(state, XTR_AUDIO_VOICES);

        auto cars = 0x8e16dau;
        sem::cmp16(cpu_, runtime_.read16(0x8e1414), 0);
        if (!cpu_.z) {
            sem::cmp16(cpu_, runtime_.read16(0x8e1416), 1);
            if (cpu_.z) cars += runtime_.read16(0x8e1418) * 0xe2u;
        }
        cpu_.a[0] = cars;
        cpu_.a[5] = 0x9202ca;
        cpu_.a[6] = 0xdff000;
        runtime_.write32(0x9202ac, cars);
        runtime_.write8(0x920302, 0xff);
    }

    void toggle_race_music() {
        const auto pointer = runtime_.read32(0x9217de);
        sem::logic_flags32(cpu_, pointer);
        if (!pointer) return;

        XtrRaceSoundTransport state{};
        state.module = pointer;
        state.flags = runtime_.read8(0x920300);
        cpu_.z = !(state.flags & XTR_TRACKER_ENABLED);
        xtr_toggle_race_sound(&state);
        apply_sound_transport(state, XTR_TRACKER_VOICES);
        race_audio_.relinquish_physical(XTR_TRACKER_VOICES);
        if (!(state.flags & XTR_TRACKER_ENABLED)) {
            xtr_music_stop(&race_music_);
            return;
        }
        const auto size = runtime_.read32(0x876800);
        if (!size || pointer != runtime_.read32(0x8767fc) ||
            !xtr_music_start(&race_music_, track_memory(pointer, size), size, 0, state.music_mute))
            throw FatalError{"invalid XTR race music module", pointer};
        runtime_.write32(0x9217c4, pointer);
        runtime_.write8(0x9217c8, 6);
        runtime_.write8(0x9217c9, 0);
        runtime_.write8(0x9217ca, 0);
        runtime_.write16(0x9217d2, 0);
        runtime_.write16(0x9217d8, 125);
        sem::logic_flags16(cpu_, 0);
    }

    void queue_race_music_notice() {
        xtr::queue_race_notice(cpu_, race_effect_memory());
        if (race_music_.playing)
            xtr_music_seek(&race_music_, runtime_.read8(0x9202b1));
    }

    void leave_race_display() {
        cpu_.d[0] = cpu_.d[1] = cpu_.a[0] = 0;
        cpu_.a[1] = runtime_.read32(0x8dd238);
        cpu_.a[6] = 0xdff000;
        runtime_.write16(0x8dce9a, 0xffff);
        sem::logic_flags16(cpu_, 0xffff);
    }

    XtrRaceLifecycle race_lifecycle() {
        return {
            this,
            [](void* ctx) { return static_cast<Frontend*>(ctx)->prepare_race_course(); },
            [](void* ctx) { static_cast<Frontend*>(ctx)->enter_race_display(); },
            [](void* ctx, u32 bytes) {
                auto& front = *static_cast<Frontend*>(ctx);
                const auto address = front.allocate_race_work_buffer(bytes, false);
                front.runtime_.write32(0x8df1b4, address);
                sem::logic_flags16(front.cpu_, static_cast<u16>(address));
                return address;
            },
            [](void* ctx) { static_cast<Frontend*>(ctx)->arm_race_display(); },
            [](void* ctx) {
                auto& front = *static_cast<Frontend*>(ctx);
                front.runtime_.write16(0x8e14a4, 0);
                front.cpu_.a[6] = 0xdff000;
                front.stop_race_module();
            },
            [](void* ctx) {
                auto& front = *static_cast<Frontend*>(ctx);
                front.cpu_.a[1] = front.runtime_.read32(0x8df1b4);
                front.release_registered_race_block();
            },
            [](void* ctx) { static_cast<Frontend*>(ctx)->release_registered_race_heap(); },
            [](void* ctx) { static_cast<Frontend*>(ctx)->leave_race_display(); },
        };
    }

    void start_race_lifecycle() {
        // Preserve the return frame across the translated field loop.
        for (int i = 6; i >= 0; --i) push_ram32_68020(runtime_, cpu_, cpu_.a[i]);
        for (int i = 7; i >= 0; --i) push_ram32_68020(runtime_, cpu_, cpu_.d[i]);
        runtime_.write32(0x8df1b8, cpu_.a[7]);
        u32 cursor = 0x8dce46;
        for (auto& reg : cpu_.d) { reg = runtime_.read32(cursor); cursor += 4; }
        for (unsigned i = 0; i < 7; ++i) { cpu_.a[i] = runtime_.read32(cursor); cursor += 4; }

        const auto lifecycle = race_lifecycle();
        if (xtr_race_enter(&lifecycle)) {
            push_ram32_68020(runtime_, cpu_, 0x90fb6c);
            cpu_.pc = 0x91cb78;
        } else {
            return_from_race_lifecycle();
        }
    }

    void return_from_race_lifecycle() {
        for (auto& reg : cpu_.d) reg = pop_ram32_68020(runtime_, cpu_);
        for (unsigned i = 0; i < 7; ++i) cpu_.a[i] = pop_ram32_68020(runtime_, cpu_);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void set_race_scene_display(bool active) {
        const auto display = active ? runtime_.read32(0x8e1450) : 0x11758u;
        runtime_.write16(0x8e14a4, active);
        runtime_.write32(0x8dce92, display);
        sem::logic_flags32(cpu_, display);
    }

    void release_race_draw_workspace() {
        const auto saved = cpu_;
        const bool wide = runtime_.read16(0x8e144c) != 0;
        std::array<u8, XTR_RACE_RELEASE_SLOTS> slots;
        const auto count = xtr_race_buffer_release_order(wide, slots.data());
        for (unsigned i = 0; i < count; ++i) {
            const unsigned slot = slots[i];
            if (slot == 3 || slot == 6) {
                for (unsigned j = slot; j < slot + 3; ++j) {
                    const auto field = 0x902224 + 4u * j;
                    runtime_.write32(field, runtime_.read32(field) - 16u);
                }
            }
            const auto ptr = slot == XTR_RACE_DISPLAY_SCRATCH ? 0x8e1450u :
                             slot == XTR_RACE_RASTER_SCRATCH ? 0x90224cu : 0x902224 + 4u * slot;
            cpu_.a[1] = runtime_.read32(ptr);
            release_registered_race_block();
        }
        const auto status = cpu_.sr();
        const auto released = cpu_.d[0];
        cpu_ = saved;
        cpu_.set_sr(status);
        cpu_.d[0] = released;
        if (!wide) sem::logic_flags16(cpu_, 0);
    }

    void finish_race_scene() {
        // Export before releasing the indexed buffers and clearing the
        // course reference. The FrontEnd releases the course separately.
        call(0x91923e);
        release_race_draw_workspace();
        if (!(runtime_.read16(0x8dce9a) & 0x8000u)) {
            runtime_.write16(0x8dce9a, 1);
            clear_race_keyboard();
        }
        runtime_.write32(0x8e1fa2, 0);
        cpu_.d[0] = 1;
        cpu_.a[6] = 0xdff000;
        sem::logic_flags32(cpu_, 0);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void enter_race_scene() {
        // $91cb78: keep the startup stage ordering while the remaining
        // resource, scene and audio initializers are migrated.
        call(0x91af10);
        call(0x918c9a);
        call(0x91ad0a);
        call(0x919334);
        setup_race_viewport();
        initialize_race_draw_workspace();
        bind_race_raster();
        rebuild_road_projection();
        fill_gradient_scratch();
        call(0x917fde);
        call(xtr::race_hud_entry);

        cpu_.a[6] = 0xdff000;
        if (runtime_.read16(0x8e1414)) {
            // Original serial-link handshake. No SDL transport is installed.
            const auto settings = cpu_.a[0] = runtime_.read32(0x8e1f60);
            cpu_.d[0] = (cpu_.d[0] & 0xffffff00u) | runtime_.read8(settings + 0x49);
            cpu_.d[1] = (cpu_.d[1] & 0xffffff00u) | runtime_.read8(settings + 0x48);
            const auto timeout = runtime_.read16(settings + 0x4c);
            cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | timeout;
            sem::logic_flags16(cpu_, timeout);
            call(0x91c3ee);
            if (cpu_.d[0]) {
                cpu_.a[0] = settings;
                runtime_.write16(settings + 0x60, 1);
                sem::logic_flags16(cpu_, 1);
                finish_race_scene();
                return;
            }
        }
        cpu_.a[6] = 0xdff000;
        cpu_.a[0] = runtime_.read32(0x8e140a);
        cpu_.d[0] = (cpu_.d[0] & 0xffffff00u) | runtime_.read8(0x920300);
        cpu_.d[1] = runtime_.read32(0x90fa1a);
        const auto sound = runtime_.read16(0x90fa1e);
        cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | sound;
        sem::logic_flags16(cpu_, sound);
        call(0x91fa90);
        set_race_scene_display(true);
        push_ram32_68020(runtime_, cpu_, 0x91cbfe);
        cpu_.pc = xtr::race_field_wait;
    }

    void acquire_race_frame() {
        if (xtr::race_view_count(ram_) > 1) {
            race_frame_.resize(xtr::width * xtr::screen_height);
            xtr::read_split_road(ram_, race_frame_);
        } else {
            const auto source = xtr::live_road_bytes(ram_);
            race_frame_.resize(source.size());
            xtr::read_index_pixels(race_frame_, source);
        }
        ++race_frames_;
    }

    void copy_race_words(u32 source, u32 dest, unsigned words) {
        for (unsigned i = 0; i < words; ++i)
            runtime_.write16(dest + 2u * i, runtime_.read16(source + 2u * i));
    }

    void import_race_controls(u32 source) {
        constexpr u32 devices = 0x912c34, buttons = 0x912ce4, keyboard = 0x912e14;
        constexpr unsigned axis_fields[]{4, 8, 0x10, 0x20};
        auto initial_input = runtime_.read32(0x912c2a);
        for (unsigned slot = 0; slot < XTR_START_CONTROLLERS; ++slot) {
            const auto* raw = track_memory(source + slot * XTR_START_CONTROL_BYTES, XTR_START_CONTROL_BYTES);
            const auto binding = xtr_start_controls(raw, slot);
            initial_input |= binding.initial_mask;
            if (binding.keyboard) {
                for (unsigned key = 0; key < 5; ++key)
                    runtime_.write32(keyboard + 4u * raw[4 + key], binding.key_masks[key]);
                continue;
            }
            const auto socket = binding.socket;
            runtime_.write16(0x912c2e + 2u * std::min<unsigned>(socket, 2), binding.selector);
            for (unsigned axis = 0; axis < 4; ++axis)
                runtime_.write32(devices + 0x2c * socket + axis_fields[axis], binding.axes[axis]);
            for (unsigned button = 0; button < 6; ++button)
                runtime_.write32(buttons + 0x18 * socket + 4u * button, binding.buttons[button]);
        }
        runtime_.write32(0x912c2a, initial_input);
        constexpr unsigned diagonal_fields[]{0x14, 0x18, 0x24, 0x28};
        for (unsigned socket = 0; socket < XTR_START_CONTROLLERS; ++socket) {
            const auto base = devices + 0x2c * socket;
            std::array<u32, 4> axes{}, diagonals{};
            for (unsigned axis = 0; axis < 4; ++axis)
                axes[axis] = runtime_.read32(base + axis_fields[axis]);
            xtr_start_control_diagonals(axes.data(), diagonals.data());
            for (unsigned axis = 0; axis < 4; ++axis)
                runtime_.write32(base + diagonal_fields[axis], diagonals[axis]);
        }
    }

    u32 race_tuning_slot(u16 id) {
        if (id >= 8)
            throw FatalError{"invalid XTR race tuning slot", id};
        return 0x8e157a + 0x2c * id;
    }

    void import_race_tuning(u32 settings, XtrRaceMode mode) {
        constexpr u32 cars = 0x8e16da, stride = 0xe2;
        const auto drivers = runtime_.read32(settings + 0x50);
        const auto tuning = runtime_.read32(settings + 0x54);
        for (unsigned i = 0; i < 8; ++i) {
            const auto car = cars + i * stride;
            const auto driver = drivers + i * 0x22;
            const auto slot = runtime_.read16(driver + 2);
            runtime_.write16(car + 0x30, slot);
            if (mode.mode == 0 && runtime_.read8(driver + 0x18)) {
                runtime_.write16(car + 0x20, 6);
                runtime_.write16(car + 0x2c, 6);
            }
            runtime_.write8(driver + 0x18, 0);
            const auto dest = race_tuning_slot(slot) + 0x18;
            const auto source = tuning + 0x2c * slot + 0x18;
            copy_race_words(source, dest, 5);
            if (runtime_.read16(driver)) {
                if ((mode.mode || runtime_.read16(0x8e1542)) && !runtime_.read16(0x8e140e))
                    runtime_.write16(dest, runtime_.read16(0x901bc4 + 2u * slot));
                copy_race_words(source + 10, dest + 10, 4);
            }
            runtime_.write16(driver + 4, 1);
        }
    }

    void apply_race_tuning_overrides(u32 settings, u32 controls) {
        constexpr u32 cars = 0x8e16da, stride = 0xe2;
        const auto home = runtime_.read16(0x8e1418);
        const auto visitors = runtime_.read16(0x8e141a);
        if (unsigned(home) + visitors > 8)
            throw FatalError{"invalid XTR human roster", 0x8e1418};
        const bool visiting_view = runtime_.read16(0x8e1416) != 0;
        const auto override_tuning = [&](unsigned start, unsigned count, u32 input) {
            for (unsigned i = 0; i < count; ++i) {
                if (!runtime_.read8(input + i * XTR_START_CONTROL_BYTES + 3))
                    continue;
                const auto car = cars + (start + i) * stride;
                runtime_.write16(car + 0x4a, 1);
                copy_race_words(0x8e154e + 0x18, race_tuning_slot(runtime_.read16(car + 0x30)) + 0x18, 9);
            }
        };
        override_tuning(visiting_view ? home : 0, visiting_view ? visitors : home, controls);
        if (runtime_.read16(0x8e1414))
            override_tuning(visiting_view ? 0 : home, visiting_view ? home : visitors,
                            runtime_.read32(settings + 0x6e));
    }

    void import_race_settings() {
        const auto settings = runtime_.read32(0x8e1f60);
        const auto mode = xtr_race_mode(runtime_.read16(settings));
        runtime_.write16(0x8e1540, static_cast<u16>(mode.mode));
        if (mode.special) runtime_.write16(0x8e1542, 1);
        runtime_.write16(0x8e1412, runtime_.read16(settings + 2) - 1u);
        if (mode.mode == 0) runtime_.write16(0x8e1522, runtime_.read16(settings + 4));
        if (mode.mode < 0) runtime_.write16(0x90fa18, runtime_.read16(settings + 6));
        runtime_.write8(0x90d72f, runtime_.read8(settings + 8));
        runtime_.write16(0x90d72e, 1u - runtime_.read16(0x90d72e));
        runtime_.write8(0x8e140f, runtime_.read8(settings + 9));
        runtime_.write16(0x8e1418, runtime_.read16(settings + 0xa));
        runtime_.write16(0x8e141a, runtime_.read16(settings + 0xc));
        runtime_.write16(0x8e1420, runtime_.read16(settings + 0xe));
        runtime_.write8(0x920300, runtime_.read8(settings + 0x10));
        runtime_.write8(0x90fa1f, runtime_.read8(settings + 0x11));
        const auto demo_input = runtime_.read32(settings + 0x14);
        runtime_.write16(0x8e1410, demo_input != 0);
        runtime_.write32(0x90fa1a, demo_input);
        runtime_.write32(0x8e1fa2, runtime_.read32(settings + 0x38));
        runtime_.write16(0x8e1520, runtime_.read16(settings + 0x3c));
        const auto controls = runtime_.read32(settings + 0x3e);
        if (runtime_.read8(settings + 0x42))
            copy_race_words(runtime_.read32(settings + 0x44), 0x8df6e8, 0x1c5);
        runtime_.write8(0x8e1417, runtime_.read8(settings + 0x48));
        runtime_.write16(0x8e1414, runtime_.read8(settings + 0x4a) & 0x80
                         ? runtime_.read8(settings + 0x49) + 1u : 0);
        runtime_.write16(0x90cee2, runtime_.read16(settings + 0x4c));
        runtime_.write16(0x90cee4, runtime_.read16(settings + 0x4e));
        copy_race_words(runtime_.read32(settings + 0x58), 0x8e1eda, 8);
        const auto seed = runtime_.read32(settings + 0x5c);
        runtime_.write32(0x91cd88, seed);
        runtime_.write32(0x91cd8c, seed);
        import_race_tuning(settings, mode);
        runtime_.write16(0x90fb20, static_cast<u16>(static_cast<std::int8_t>(runtime_.read8(settings + 0x66))));
        runtime_.write16(0x90fb22, static_cast<u16>(static_cast<std::int8_t>(runtime_.read8(settings + 0x69))));
        import_race_controls(controls);
        apply_race_tuning_overrides(settings, controls);
        runtime_.write16(settings + 0x60, 2);
        runtime_.write16(0x8e14d2, 0);
        cpu_.a[0] = settings;
        sem::logic_flags16(cpu_, 0);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void setup_race_course() {
        const auto rules = xtr_race_start_rules({
            runtime_.read16(0x8e1418), runtime_.read16(0x8e141a), runtime_.read16(0x8e1420),
            runtime_.read16(0x8e1404), runtime_.read16(0x8e1406),
            static_cast<std::int16_t>(runtime_.read16(0x8e1540)),
            static_cast<std::int16_t>(runtime_.read16(0x8e1412)),
            runtime_.read16(0x8e1542) != 0, runtime_.read16(0x8e1416) != 0,
            runtime_.read16(0x8e1410) != 0, runtime_.read16(0x90d72e) == 0,
        });
        if (rules.total == 0 || rules.total > 8)
            throw FatalError{"invalid XTR starting field size", 0x919334};
        for (const auto address : {0x8e14b6u, 0x8e14c2u, 0x8e14c6u, 0x8e14beu})
            runtime_.write32(address, 0);
        runtime_.write16(0x8e141c, rules.local);
        runtime_.write16(0x8e1422, rules.total);
        if (!rules.demo) runtime_.write16(0x8e1410, 0);
        runtime_.write16(0x8e1404, rules.first_power_limit);
        runtime_.write16(0x8e1406, rules.second_power_limit);
        runtime_.write16(0x90d730, rules.items_locked);
        constexpr std::pair<u32, u16> startup_words[] = {
            {0x912c14, 0xffff}, {0x912c16, 1}, {0x903b1a, 0xffff}, {0x8e1506, 0},
            {0x8e151c, 2}, {0x8e151e, 1}, {0x90ecc4, 5}, {0x90ecc6, 100},
            {0x8e1536, 0}, {0x8e1538, 0}, {0x8e153a, 1}, {0x8e153c, 0},
            {0x8e1464, 0}, {0x8e144e, 0},
        };
        for (auto [address, value] : startup_words) runtime_.write16(address, value);
        runtime_.write16(0x8e153e, runtime_.read16(0x8e1414) >= 2 ? runtime_.read16(0x90cee4) - 1u : 0);
        runtime_.write32(0x8dfa80, runtime_.read16(cpu_.a[0] + 0x36) & 0x30u ? 0x8dfad4 : 0x8dfa84);

        // Bind the authored course fields to the legacy Race consumers.
        const auto track = runtime_.read32(0x8e1fa2);
        constexpr std::pair<u32, u32> pointers[] = {
            {0x5c, 0x8e1fa6}, {0x64, 0x8e1fae}, {0x60, 0x8e1faa}, {0xb6, 0x8e1fb2},
            {0xa6, 0x8e1fb6}, {0xaa, 0x8e1fba}, {0xae, 0x8e1fbe}, {0xb2, 0x8e1fc2},
            {0x146, 0x8e1fd4}, {0x112, 0x8e1fca}, {0x14e, 0x8e140a}, {0x74, 0x8e1fc6},
            {0x7c, 0x900f2c}, {0x80, 0x900f30}, {0xc2, 0x902352}, {0xc6, 0x90234a},
        };
        for (auto [source, dest] : pointers) runtime_.write32(dest, runtime_.read32(track + source));
        runtime_.write16(0x8e1f9e, runtime_.read16(track + 0xba));
        runtime_.write16(0x8e1fa0, runtime_.read16(track + 0xbc));
        runtime_.write16(0x8e1fd8, runtime_.read16(track + 0x144));
        const auto surface = runtime_.read16(track + 0x140);
        runtime_.write16(0x8e1fce, surface);
        runtime_.write32(0x90ced6, runtime_.read32(0x90ce8e + 4u * sign_extend_16(surface)));
        const auto surface_limit = runtime_.read16(track + 0x142);
        runtime_.write16(0x8e1fd0, surface_limit);
        runtime_.write16(0x8e1fd2, xtr_course_surface_limit(surface_limit));
        runtime_.write16(0x8e1fda, 0);
        runtime_.write16(0x9047e8, runtime_.read16(track + 0xbe) - 1u);
        runtime_.write16(0x902348, runtime_.read16(track + 0xc0) - 1u);
        runtime_.write32(0x90234e, track + 0xfa);
        for (const auto address : {0x9047e4u, 0x903558u, 0x9047e6u, 0x904482u})
            runtime_.write16(address, 0xffff);
        for (unsigned i = 0; i < 8; ++i) {
            runtime_.write16(0x902372 + i * 0x1e8, 0xffff);
            runtime_.write32(0x8e1efa + 4 * i, ((i + 1u) << 16) | (0xffffu - i));
        }
        for (unsigned i = 0; i < rules.total; ++i)
            runtime_.write16(0x8e1efa + 4 * i, runtime_.read16(0x8e1eda + 2 * i) + 1u);
        cpu_.a[4] = 0x8e16da;
        cpu_.a[5] = track;
        initialize_course_palette(track);
        cpu_.pc = 0x91974c;
    }

    void initialize_course_palette(u32 track) {
        constexpr u32 sprite_bank = 0x91f570, course_bank = 0x91ef3c, stride = 0x108;
        const auto colours = runtime_.read32(track + 0x78);
        runtime_.write32(colours, 0); // Original reserved black entry.
        XtrPaletteWords words{};
        for (unsigned bank = 0; bank < 8; ++bank) {
            const auto table = bank < 2 ? sprite_bank + bank * stride : course_bank + (bank - 2) * stride;
            for (unsigned i = 0; i < XTR_COURSE_PALETTE_SIZE; ++i) {
                words = xtr_split_course_rgb(runtime_.read32(colours + 4u * (bank * XTR_COURSE_PALETTE_SIZE + i)));
                runtime_.write16(table + 4u * i, words.high);
                runtime_.write16(table + 0x84 + 4u * i, words.low);
            }
        }
        // Retain the palette setup's register handoff to the next stage.
        cpu_.a[0] = colours + 1024;
        cpu_.a[1] = course_bank + 6 * stride;
        cpu_.a[2] = cpu_.a[1] - 4;
        cpu_.d[0] = words.high & 0xf00u;
        cpu_.d[1] = words.low & 0xf00u;
        cpu_.d[2] = words.low;
        cpu_.d[6] |= 0xffffu;
        cpu_.d[7] |= 0xffffu;
        cpu_.x = false;
        sem::logic_flags16(cpu_, words.low);
    }

    void write_start_pose(u32 car, XtrGridPlacement pose) {
        runtime_.write32(car + 0x6c, pose.position.x);
        runtime_.write32(car + 0x70, pose.position.z);
        runtime_.write16(car + 0x5a, pose.position.heading);
        runtime_.write16(car + 0x8a, pose.position.heading);
        runtime_.write32(car + 0x56, pose.fixed_heading);
        runtime_.write32(car + 0x5c, pose.fixed_heading);
        runtime_.write32(car + 0x8e, pose.camera_x);
        runtime_.write32(car + 0x92, pose.camera_z);
        runtime_.write16(car + 0x96, pose.camera_cell_x);
        runtime_.write16(car + 0x98, pose.camera_cell_z);
    }

    void setup_race_grid() {
        constexpr u32 cars = 0x8e16da, stride = 0xe2;
        const auto count = runtime_.read16(0x8e1422);
        const auto track = runtime_.read32(0x8e1fa2);
        const auto authored_pose = [&](unsigned slot) -> XtrStartPose {
            return {runtime_.read32(track + 0x04 + 4 * slot), runtime_.read32(track + 0x24 + 4 * slot),
                    runtime_.read16(track + 0x44 + 2 * slot)};
        };
        auto grid = xtr_start_grid(authored_pose(0));
        const auto route = runtime_.read32(0x8e1fc2);
        const auto gear_limit = runtime_.read32(0x901bd4);
        const auto traction_limit = runtime_.read32(0x901be4);
        for (unsigned i = 0; i < count; ++i) {
            const auto slot = runtime_.read16(0x8e1eda + 2 * i);
            if (slot >= 8) throw FatalError{"invalid XTR starting grid slot", 0x8e1eda + 2 * i};
            const auto car = cars + stride * slot;
            const auto placement = xtr_next_grid_place(&grid);
            write_start_pose(car, placement);
            runtime_.write16(car + 0x74, placement.cell_x);
            runtime_.write16(car + 0x76, placement.cell_z);
            runtime_.write16(car + 0xaa, count == 1 ? 0 : i + 1);
            runtime_.write16(car + 0xa2, count == 1 ? 12 : 0);
            runtime_.write32(car + 0x82, car);
            runtime_.write32(car + 0x3c, 0);
            constexpr std::pair<u32, u16> car_seed[] = {
                {0x00, 0xb68e}, {0x04, 0}, {0x1a, 0}, {0x1c, 0}, {0x34, 0},
                {0x52, 0}, {0x54, 0}, {0x64, 0}, {0x6a, 0}, {0x78, 0}, {0x86, 0x55},
                {0x88, 0x298}, {0x9a, 0xfff6}, {0x9c, 0xfff6}, {0xa0, 0},
                {0xb0, 0}, {0xb2, 0}, {0xbe, 0}, {0xc8, 0x18}, {0xca, 0xffff}, {0xcc, 0x2ee},
            };
            for (auto [offset, value] : car_seed) runtime_.write16(car + offset, value);
            runtime_.write16(car + 0x46, runtime_.read16(gear_limit + 2u * sign_extend_16(runtime_.read16(car + 0x44))));
            runtime_.write16(car + 0x48, runtime_.read16(traction_limit + 2u * sign_extend_16(runtime_.read16(car + 0x42))));
            runtime_.write16(car + 0xae, runtime_.read16(0x8e1f9e) - 1u);
            const auto profile = 0x8e157a + 0x2c * runtime_.read16(car + 0x30);
            const auto model = runtime_.read32(profile + 0x14);
            runtime_.write16(car + 0x7c, runtime_.read16(model));
            runtime_.write16(car + 0x7e, runtime_.read16(model + 0x30));
            runtime_.write16(car + 0x80, runtime_.read16(model + 2));
            const auto lookahead = runtime_.read16(car + 0xc6);
            runtime_.write16(car + 0xc4, lookahead);
            runtime_.write16(car + 0xc0, xtr_start_route_target(
                runtime_.read16(route), runtime_.read16(route + 4), lookahead));
            runtime_.write16(car + 0xc2, xtr_start_route_target(
                runtime_.read16(route + 2), runtime_.read16(route + 6), lookahead));
            runtime_.write8(car + 0xb4, 1);
        }
        if (count == 1) {
            runtime_.write16(0x8e1522, 2);
            runtime_.write16(0x90d72e, 1);
        }
        if (runtime_.read16(0x8e1540) & 0x8000u)
            for (unsigned i = 0; i < count; ++i)
                write_start_pose(cars + stride * i, xtr_start_pose(authored_pose(i)));
        if (!xtr::prepare_extra_view(cpu_, race_effect_memory()))
            throw FatalError{"invalid XTR opening camera", xtr::extra_view_setup};
    }

    void clear_race_dust() {
        for (unsigned offset = 0; offset < 8 * 0x1e8; offset += 4)
            runtime_.write32(0x902372 + offset, 0xffffffffu);
    }

    void setup_race_roster() {
        constexpr u32 cars = 0x8e16da, stride = 0xe2;
        const auto mode = static_cast<std::int16_t>(runtime_.read16(0x8e1540));
        const XtrStartingRoster roster{
            runtime_.read16(0x8e1418), runtime_.read16(0x8e141a), runtime_.read16(0x8e141c),
            runtime_.read16(0x8e1416) != 0, runtime_.read16(0x8e1414) != 0,
            mode < 0, runtime_.read16(0x8e140e) != 0,
        };
        const unsigned humans = roster.home + roster.visitors;
        const unsigned total = humans + runtime_.read16(0x8e1420);
        if (total > 8 || roster.local > 4)
            throw FatalError{"invalid XTR roster for Race initialization", 0x919ace};
        if (total > humans) {
            // The original takes this lookup index from A0, not the
            // computer car being initialized. A0 still names the source
            // used by the extra-camera setup in the preceding stage.
            const auto source_index = runtime_.read16(cpu_.a[0] + 0x30);
            const auto tune = 0x8e157au + sign_extend_16(static_cast<u16>(source_index * 0x2cu));
            const auto ai_seed = runtime_.read16(tune + 0x2a);
            for (unsigned i = humans; i < total; ++i)
                runtime_.write16(cars + i * stride + 0xce, ai_seed);
        }
        for (unsigned i = 0; i < total; ++i) {
            const auto car = cars + i * stride;
            const auto seat = xtr_starting_seat(roster, i);
            runtime_.write16(car + 2, static_cast<u16>(seat.controller));
            if (seat.local_view) runtime_.write16(car + 0x1a, 1);
            const auto profile = seat.profile == XTR_CAR_PROFILE_ARENA ? 0x90d75au :
                seat.profile == XTR_CAR_PROFILE_SHARED ? 0x90d782u :
                0x90d782u + sign_extend_16(static_cast<u16>(runtime_.read16(car + 0x30) * 0x28u));
            runtime_.write32(car + 0xba, profile);
        }

        const auto gear_limit = runtime_.read32(0x901bd4);
        const auto traction_limit = runtime_.read32(0x901be4);
        const bool replace_models = runtime_.read16(0x90fb20) != 0;
        constexpr std::pair<u32, u32> tuning_words[] = {
            {0x18, 0x40}, {0x1e, 0x42}, {0x20, 0x44}, {0x22, 0x4c},
            {0x24, 0x4e}, {0x26, 0x50}, {0x28, 0xc6},
        };
        for (unsigned i = 0; i < 8; ++i) {
            const auto car = cars + i * stride;
            const auto id = runtime_.read16(car + 0x30);
            const auto profile = race_tuning_slot(id);
            runtime_.write32(car + 0xa6, 0);
            runtime_.write32(car + 0x38, runtime_.read32(profile + 0x1a));
            for (auto [source, dest] : tuning_words)
                runtime_.write16(car + dest, runtime_.read16(profile + source));
            runtime_.write16(car + 0x46, runtime_.read16(gear_limit + 2u * sign_extend_16(runtime_.read16(car + 0x44))));
            runtime_.write16(car + 0x48, runtime_.read16(traction_limit + 2u * sign_extend_16(runtime_.read16(car + 0x42))));
            if (replace_models && runtime_.read16(car + 2)) {
                runtime_.write32(profile + 0x14, 0x905602);
                const auto model = runtime_.read32(0x8e1546);
                copy_race_words(model + 0x80, model + 0x10 * id, 8);
            }
        }
        for (unsigned i = roster.local; i < 4; ++i) {
            const auto inactive = 0x90fa08u - 8u * (i - roster.local + 1u);
            runtime_.write32(inactive, 0xffffffffu);
            runtime_.write32(inactive + 4, 0xffffffffu);
        }

        const auto objects = runtime_.read32(0x902352);
        const auto last = static_cast<std::int16_t>(runtime_.read16(0x9047e8));
        int active_last = last;
        for (int i = 0; i <= last; ++i) {
            const auto object = objects + 16u * i;
            const auto kind = static_cast<std::int16_t>(runtime_.read16(object + 0xc));
            switch (xtr_start_object(kind, mode, runtime_.read16(0x8e1542) != 0)) {
            case XTR_START_OBJECT_DISABLE:
                runtime_.write16(object + 2, 0);
                --active_last;
                break;
            case XTR_START_OBJECT_VARIANT_1:
            case XTR_START_OBJECT_VARIANT_2:
                runtime_.write16(object + 0xe, 0);
                runtime_.write32(object + 8, kind > 100 ? 0x90537a : 0x905356);
                break;
            case XTR_START_OBJECT_KEEP: break;
            }
        }
        runtime_.write16(0x9047e8, static_cast<u16>(active_last));
        clear_race_dust();
        const auto dust = static_cast<std::int16_t>(runtime_.read16(0x8dfa70));
        for (unsigned i = 0; i < 8; ++i) {
            const auto slot = xtr_start_dust_slot(dust, roster, i);
            runtime_.write32(cars + i * stride + 0x16, slot < 0 ? 0 : 0x902372u + slot * 0x1e8u);
        }
        call(0x919d54);
        cpu_.a[6] = 0xdff000; // The translated caller retains the register token, without a blitter wait.
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void stage_race_status_art() {
        const auto scratch = allocate_race_work_buffer(XTR_STATUS_ART_BYTES, true);
        XtrStatusArt art{};
        if (!xtr_stage_race_status_art(race_effect_memory(), scratch, &art))
            throw FatalError{"invalid XTR status artwork roster", 0x919d54};
        cpu_.a[0] = art.best;
        cpu_.a[1] = XTR_STATUS_BLANK;
        cpu_.a[2] = art.last_source;
        cpu_.a[3] = art.last_destination;
        cpu_.a[4] = art.next_car;
        cpu_.d[1] = art.last_column;
        cpu_.d[5] |= 0xffffu;
        cpu_.d[6] |= 0xffffu;
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | (art.blank_columns ? 0xffffu : 0);
        const auto registers = cpu_;
        cpu_.a[1] = scratch;
        release_registered_race_block();
        const auto result = cpu_.d[0];
        const auto flags = cpu_.ccr();
        cpu_ = registers;
        cpu_.d[0] = result;
        cpu_.set_ccr(flags);
    }

    XtrRaceBufferLayout race_buffer_layout() {
        return xtr_race_buffer_layout(runtime_.read16(0x8e144c) != 0,
                                      (runtime_.read16(0x8e143e) & 0x8000u) != 0);
    }

    void setup_race_viewport() {
        constexpr u32 heights = 0x8df34c, selectors = 0x8dfa68, stride = 14;
        const auto local = runtime_.read16(0x8e141c);
        const bool extra = runtime_.read16(0x8e1ecc) != 0;
        const unsigned layout = local - !extra;
        if (layout >= XTR_VIEW_LAYOUTS)
            throw FatalError{"invalid XTR viewport layout", 0x8e141c};
        const auto selector = selectors + 2u * layout;
        const unsigned preset = runtime_.read16(selector);
        if (preset >= XTR_VIEW_PROFILES)
            throw FatalError{"invalid XTR viewport preset", selector};
        const auto bank = runtime_.read16(0x8e143e) & 0x8000u ? 0x8df6e8u : 0x8df8a8u;
        const auto row = bank + layout * XTR_VIEW_PROFILES * stride;
        XtrViewProfile profiles[XTR_VIEW_PROFILES];
        u16 rows[XTR_VIEW_PROFILES];
        for (unsigned i = 0; i < XTR_VIEW_PROFILES; ++i) {
            const auto p = row + stride * i;
            profiles[i] = {runtime_.read16(p), runtime_.read16(p + 2), runtime_.read16(p + 4),
                runtime_.read16(p + 6), runtime_.read16(p + 8), runtime_.read16(p + 10), runtime_.read16(p + 12)};
            rows[i] = runtime_.read16(heights + i * 2u);
        }
        const auto view = xtr_race_viewport(profiles, rows, preset, local, extra, runtime_.read16(0x8e144c) != 0);
        const auto profile = row + stride * view.preset;
        if (view.reset_preset) {
            runtime_.write16(selector, view.preset);
            runtime_.write16(row + stride * preset + 10, 2);
            runtime_.write16(profile + 10, view.profile.vertical_step);
        }
        runtime_.write32(0x8df6e4, profile);
        runtime_.write16(0x8e1424, view.profile.horizontal_step);
        runtime_.write16(0x8e1426, view.profile.vertical_step);
        runtime_.write16(0x8e1428, view.width);
        runtime_.write16(0x8e142a, view.height);
        runtime_.write16(0x8e142c, view.buffer_height);
        runtime_.write16(0x8e142e, view.total_height);
        runtime_.write16(0x8e1430, view.double_width);
        runtime_.write16(0x8e1432, view.double_height);
        runtime_.write16(0x8e1434, view.quarter_width);
        runtime_.write16(0x8e1436, view.profile.camera_height);
        runtime_.write16(0x8e1438, view.horizon);
        runtime_.write16(0x8e143a, view.profile.panorama);
        runtime_.write16(0x8e14b4, view.profile.frame_cap);

        // Keep the status and display geometry consumed by the remaining
        // original raster callbacks. None of these writes touch hardware.
        for (unsigned i = 0; i < 8; ++i)
            runtime_.write8(0x91b6a0 + i * 16u, static_cast<u8>(view.display_top));
        runtime_.write16(0x91b720, view.status_origin);
        runtime_.write8(0x91b6a1, static_cast<u8>(view.left_inset));
        runtime_.write8(0x91b6b1, static_cast<u8>(view.left_inset));
        runtime_.write8(0x91b6c1, static_cast<u8>(view.right_inset));
        runtime_.write16(0x91f77c, view.display_control);
        runtime_.write16(0x91f790, view.row_modulo);
        runtime_.write8(0x91f798, static_cast<u8>(view.display_top));
        runtime_.write8(0x91f799, static_cast<u8>(view.display_left));
        runtime_.write8(0x91f79c, static_cast<u8>(view.display_bottom));
        runtime_.write8(0x91f79d, static_cast<u8>(view.display_right));
        runtime_.write8(0x91f7a1, static_cast<u8>(view.window_left));
        runtime_.write8(0x91f7a5, static_cast<u8>(view.window_right));
        for (const u32 address : {0x91f7a6u, 0x91f7f6u, 0x91fa72u})
            runtime_.write8(address, static_cast<u8>(view.window_bottom));
        runtime_.write8(0x91f818, static_cast<u8>(view.strip_top));
        runtime_.write8(0x91f81c, static_cast<u8>(view.strip_bottom));

        // Preserve the scratch register widths at the translated return.
        cpu_.a[0] = profile;
        cpu_.a[1] = row;
        cpu_.a[3] = heights;
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | (view.double_width ? view.width : view.strip_bottom);
        cpu_.d[1] = view.display_rows;
        cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | view.right_inset;
        cpu_.d[3] = (cpu_.d[3] & 0xffff0000u) | view.height;
        cpu_.x = view.double_width ? (view.profile.width & 0x8000u) != 0 : view.strip_bottom < view.strip_top;
        sem::logic_flags16(cpu_, view.double_width ? view.width : 0);
    }

    void restore_race_heap_device_state() {
        // The original allocation wrapper drops and reacquires its
        // display ownership. SDL only carries its enabled marker.
        if (!(runtime_.read16(0x8dce9a) & 0x8000u))
            runtime_.write16(0x8dce9a, 1);
    }

    XtrRaceHeap race_heap() {
        return {
            track_memory(0x8dcec2, XTR_RACE_HEAP_BYTES), track_memory(0x8dd1e2, 4), this,
            [](void* context, u32 bytes, u32 flags) {
                auto& front = *static_cast<Frontend*>(context);
                const auto address = front.services_->allocate_race_block(front.cpu_, bytes, flags);
                front.restore_race_heap_device_state();
                return address;
            },
            [](void* context, u32 address, u32 bytes) {
                auto& front = *static_cast<Frontend*>(context);
                front.services_->release_race_block(front.cpu_, address, bytes);
                front.restore_race_heap_device_state();
            },
            [](void* context, u32 address, u32 bytes) {
                return static_cast<Frontend*>(context)->track_memory(address, bytes);
            },
        };
    }

    static void check_race_heap(XtrRaceHeapResult result) {
        switch (result.status) {
        case XTR_RACE_HEAP_OK:
        case XTR_RACE_HEAP_EMPTY: return;
        case XTR_RACE_HEAP_FULL: throw FatalError{"XTR Race allocation registry is full", 0x8dcec2};
        case XTR_RACE_HEAP_NO_MEMORY: throw FatalError{"XTR Race allocation exhausted its pool", result.address};
        case XTR_RACE_HEAP_BAD_ENTRY: throw FatalError{"invalid XTR Race allocation record", result.address};
        case XTR_RACE_HEAP_GUARD: throw FatalError{"XTR Race allocation tail marker differs", result.address};
        case XTR_RACE_HEAP_SUM: throw FatalError{"XTR Race allocation registry address sum differs", 0x8dd1e2};
        case XTR_RACE_HEAP_UNKNOWN: throw FatalError{"XTR Race released an unregistered buffer", result.address};
        }
    }

    u32 allocate_registered_race_block(u32 bytes, u32 flags) {
        auto heap = race_heap();
        const auto result = xtr_race_heap_allocate(&heap, bytes, flags);
        check_race_heap(result);
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | (XTR_RACE_HEAP_SLOTS - 1u - result.slot);
        cpu_.a[0] = result.address + bytes - 2;
        cpu_.x = runtime_.read32(0x8dd1e2) < result.address;
        sem::logic_flags16(cpu_, 0xfade);
        return result.address;
    }

    void release_registered_race_block() {
        auto heap = race_heap();
        const auto address = cpu_.a[1];
        const auto sum = runtime_.read32(0x8dd1e2);
        const auto result = xtr_race_heap_release(&heap, address);
        check_race_heap(result);
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | (XTR_RACE_HEAP_SLOTS - 1u - result.slot);
        cpu_.a[1] = address;
        cpu_.x = sum < address;
        if (!address) cpu_.a[0] = 0x8dcec2 + 8 * result.slot;
        cpu_.d[0] = address != 0;
        sem::logic_flags32(cpu_, cpu_.d[0]);
    }

    void release_registered_race_heap() {
        auto heap = race_heap();
        const auto tail = runtime_.read32(0x8dcec2 + XTR_RACE_HEAP_BYTES - 8);
        cpu_.x = false;
        check_race_heap(xtr_race_heap_release_all(&heap));
        cpu_.a[0] = 0x8dcec2 + XTR_RACE_HEAP_BYTES;
        if (!tail) cpu_.a[1] = 0;
        cpu_.d[0] = tail != 0;
        cpu_.d[7] |= 0xffffu;
        sem::logic_flags32(cpu_, 0);
    }

    u32 allocate_race_work_buffer(u32 bytes, bool fast) {
        // The shared Race allocation registry includes two bookkeeping
        // bytes per request. Keep the original pool and allocation order.
        const auto saved = cpu_;
        const u32 flags = fast ? 0x10000 : 0x10002;
        runtime_.write32(0x8dd23c, flags);
        const auto address = allocate_registered_race_block(bytes + 2, flags);
        const auto carry_extend = cpu_.x;
        cpu_ = saved;
        cpu_.x = carry_extend;
        cpu_.d[0] = address;
        sem::logic_flags32(cpu_, address);
        return address;
    }

    void exchange_race_draw_banks() {
        constexpr u32 draw = 0x902230, spare = 0x90223c;
        for (unsigned i = 0; i < 3; ++i) {
            const u32 offset = i * 4u;
            const auto active = runtime_.read32(draw + offset);
            runtime_.write32(draw + offset, runtime_.read32(spare + offset));
            runtime_.write32(spare + offset, active);
            cpu_.d[i] = active;
        }
        sem::logic_flags32(cpu_, runtime_.read32(draw + 8));
    }

    void allocate_race_draw_banks() {
        const auto layout = race_buffer_layout();
        for (unsigned i = 0; i < layout.count; ++i) {
            const auto request = layout.allocate[i];
            const auto base = allocate_race_work_buffer(request.bytes, request.fast);
            runtime_.write32(0x902224 + 4u * request.slot, base + request.prefix);
        }
        cpu_.x = false;
        if (layout.swap_draw_banks) {
            exchange_race_draw_banks();
        } else if (runtime_.read16(0x8e144c)) {
            sem::logic_flags16(cpu_, runtime_.read16(0x8e143e));
        } else {
            sem::logic_flags32(cpu_, runtime_.read32(0x902238));
        }
    }

    void initialize_race_draw_workspace() {
        runtime_.write32(0x8e1450, allocate_race_work_buffer(0x1f40, false));
        runtime_.write32(0x90224c, allocate_race_work_buffer(0x8110, false));
        allocate_race_draw_banks();
        runtime_.write16(0x8e14a8, 0);
        runtime_.write16(0x8e14aa, 0);
        runtime_.write16(0x8e14ac, 0);
        runtime_.write16(0x8e14ae, 1);
        runtime_.write16(0x8e14b0, 0);
        runtime_.write16(0x8e14b2, 1);
        sem::logic_flags16(cpu_, 1);
    }

    void bind_race_raster() {
        runtime_.write16(0x8e14a6, 1);
        runtime_.write16(0x902340, 2);
        runtime_.write16(0x902342, 2);
        runtime_.write32(0x902344, runtime_.read32(0x902238));
        runtime_.write16(0x8e145c, 0xffff);
        runtime_.write16(0x8e145e, 0xffff);
        cpu_.a[2] = runtime_.read32(0x8e1450);
        cpu_.a[3] = runtime_.read32(0x902224);
        build_display_scratch();

        constexpr std::array<u32, 10> destinations{
            0x910892, 0x91088e, 0x91089a, 0x910896, 0x91089e, 0x911a7a,
            0x8e1440, 0x8e1444, 0x8e1460, 0x8e1448,
        };
        if (runtime_.read16(0x8e143e) & 0x8000u) {
            const auto profile = runtime_.read32(0x8dfa80) + (runtime_.read16(0x8e1430) ? 0u : 0x28u);
            for (unsigned i = 0; i < destinations.size(); ++i)
                runtime_.write32(destinations[i], runtime_.read32(profile + 4u * i));
            cpu_.a[0] = profile;
        } else {
            // The alternate profile leaves the $8e1440 resource alias unchanged.
            constexpr std::array<u32, 10> legacy{
                0x9101c6, 0x910556, 0x9108d8, 0x910c9e, 0x8dfb84, 0x8e0384,
                0, 0x91ce7c, 4, 0x8dfb24,
            };
            for (unsigned i = 0; i < legacy.size(); ++i)
                if (legacy[i]) runtime_.write32(destinations[i], legacy[i]);
        }

        const auto storage = xtr_viewport_storage(runtime_.read16(0x8e1428), runtime_.read16(0x8e142a));
        runtime_.write32(0x8e1514, storage.chunky_bytes);
        runtime_.write32(0x8e1518, storage.legacy_bytes);
        xtr::LiveRaceDisplay::start_palette(ram_, race_palette_);

        const auto reset_draw_words = [&](u32 car) {
            runtime_.write16(car + 0x9e, 0xfff5);
            runtime_.write16(car + 0x2e, 0xff38);
            runtime_.write16(car + 0xa4, 0xffff);
            runtime_.write16(car + 0xac, 0xffff);
        };
        const auto count = runtime_.read16(0x8e1422);
        if (!count || count > 8)
            throw FatalError{"invalid XTR car count for raster setup", 0x8e1422};
        for (unsigned i = 0; i < count; ++i) {
            const u32 car = 0x8e16da + i * 0xe2u;
            reset_draw_words(car);
            runtime_.write32(car + 0xd8, 0xffffffffu);
            runtime_.write32(car + 0xdc, 0xffffffffu);
        }
        reset_draw_words(0x8e1dea);
        runtime_.write16(0x8e1476, 1);

        cpu_.d[0] = storage.chunky_bytes;
        cpu_.d[1] = storage.legacy_bytes;
        cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | storage.legacy_row_bytes;
        cpu_.d[7] |= 0xffffu;
        cpu_.a[3] = 0x8e1dea;
        cpu_.a[6] = 0xdff000;
        cpu_.x = false;
        sem::logic_flags16(cpu_, 1);
    }

    void clear_race_draw_banks() {
        const auto layout = race_buffer_layout();
        for (const unsigned slot : {0u, 1u, 2u, 9u, 3u, 4u, 5u}) {
            const auto bytes = layout.clear_bytes[slot];
            if (!bytes) continue;
            const auto start = runtime_.read32(0x902224 + 4u * slot);
            const auto buffer = render_bytes(start, bytes, PERM_W);
            std::fill(buffer.begin(), buffer.end(), 0);
            cpu_.a[0] = start + bytes;
        }
        cpu_.d[7] = 0xffff;
        sem::logic_flags32(cpu_, 0);
    }

    void build_display_scratch() {
        if (!xtr::build_display_scratch(cpu_, race_effect_memory()))
            throw FatalError{"invalid XTR display workspace layout", xtr::build_display_scratch_entry};
    }

    void fill_gradient_scratch() {
        if (!xtr::fill_gradient_scratch(cpu_, race_effect_memory()))
            throw FatalError{"invalid XTR gradient workspace layout", xtr::fill_gradient_scratch_entry};
    }

    void refresh_race_viewport() {
        setup_race_viewport();
        clear_race_draw_banks();
        bind_race_raster();
        rebuild_road_projection();
        fill_gradient_scratch();
        animate_course_palette();

        runtime_.write16(0x8e1538, 0);
        sem::logic_flags16(cpu_, 0);
        cpu_.a[0] = 0x90f9a8;
        const auto memory = race_effect_memory();
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned d = 4; d < 8; ++d) {
                cpu_.d[d] = static_cast<u32>(static_cast<std::int16_t>(runtime_.read16(cpu_.a[0])));
                cpu_.a[0] += 2;
            }
            const auto kind = static_cast<u16>(cpu_.d[4]);
            sem::logic_flags16(cpu_, kind);
            if (!xtr_publish_driver_notice(memory, static_cast<u16>(cpu_.d[7]), kind,
                                           static_cast<u16>(cpu_.d[5]), static_cast<u16>(cpu_.d[6])))
                throw FatalError{"invalid XTR viewport notice slot", cpu_.a[0] - 8};
        }
        const auto phase = runtime_.read16(0x90ecc4);
        sem::cmp16(cpu_, phase, 5);
        if (!cpu_.z) {
            sem::cmp16(cpu_, phase, 0xfffe);
            if (static_cast<std::int16_t>(phase) > -2) {
                const auto signal = runtime_.read16(0x90d8c2);
                cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | signal;
                sem::logic_flags16(cpu_, signal);
                cpu_.pc = xtr::show_start_signal;
                if (!xtr::run_start_signal_action(cpu_, memory))
                    throw FatalError{"invalid refreshed XTR countdown signal", cpu_.pc};
            }
        }
        const auto paused = runtime_.read16(0x8e151c);
        sem::cmp16(cpu_, paused, 1);
        if (paused == 1) {
            // SDL reads the pause cells at composition time. There is no
            // legacy sprite strip or raster interrupt to republish.
            runtime_.write16(0x90cef6, 0);
            sem::logic_flags16(cpu_, 0);
        }
        const auto previous_display = runtime_.read32(0x8e146a);
        runtime_.write32(0x8dce92, previous_display);
        sem::logic_flags32(cpu_, previous_display);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void snapshot_race_view() {
        runtime_.write32(0x8e14be, runtime_.read32(0x8e14be) + 1u);
        const auto snapshot_pose = [&](u32 car) {
            const auto pose = xtr_draw_pose({
                runtime_.read16(car + 0x8e), runtime_.read16(car + 0x92), runtime_.read16(car + 0x8a),
                read_ram16_68020(runtime_, car + 0x5d), read_ram16_68020(runtime_, car + 0x57),
                runtime_.read16(car + 0x52),
            });
            runtime_.write16(car + 0x96, pose.x);
            runtime_.write16(car + 0x98, pose.z);
            runtime_.write16(car + 0x8c, pose.yaw);
            runtime_.write16(car + 0x60, pose.body_direction);
            runtime_.write16(car + 0x62, pose.slip);
            runtime_.write16(car + 0x54, pose.lean);
        };
        const bool tall = runtime_.read16(0x8e1432) != 0;
        auto car = 0x8e16dau;
        auto remaining = static_cast<u16>(runtime_.read16(0x8e1422) - 1u);
        do {
            snapshot_pose(car);
            const auto position = xtr_draw_position(
                runtime_.read16(car + 0x6c), runtime_.read16(car + 0x70), runtime_.read16(car + 0x78), tall);
            runtime_.write16(car + 0x74, position.x);
            runtime_.write16(car + 0x76, position.z);
            runtime_.write16(car + 0x7a, position.height);
            runtime_.write16(car + 0x1e, runtime_.read16(car + 0x1c));
            runtime_.write32(car + 0x12, runtime_.read32(car + 4));
            car += 0xe2;
        } while (remaining--);
        if (runtime_.read16(0x8e1ecc)) snapshot_pose(0x8e1dea);
        runtime_.write32(0x8e14ba, runtime_.read32(0x8e14b6));
        // The remaining foreground code still uses A6 as its device base.
        // SDL owns publication, so there is no display interrupt to mask.
        cpu_.a[6] = 0xdff000;
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    std::span<u8> render_bytes(u32 address, u64 size, u8 permissions) {
        for (const auto& region : ram_.regions()) {
            if (region.device || (region.perms & permissions) != permissions || address < region.start ||
                u64(address - region.start) + size > region.size)
                continue;
            if (auto* data = ram_.host_ptr(address))
                return {data, static_cast<size_t>(size)};
        }
        throw FatalError{"XTR render data is outside its mapped RAM", cpu_.pc};
    }

    void render_race_viewports() {
        constexpr u32 first_car = 0x8e16da;
        const auto frame = runtime_.read32(0x902344);
        auto viewport = frame;
        const auto first_camera = runtime_.read16(0x8e1416) ? runtime_.read16(0x8e1418) : u16(0);
        auto views = xtr_first_viewport(runtime_.read16(0x8e141c), first_camera, runtime_.read16(0x8e1ecc) != 0);
        runtime_.write32(0x8e1510, viewport);
        runtime_.write16(0x8e14d4, views.last_slot);
        runtime_.write32(0x8e14d6, first_car + views.camera_offset);
        for (;;) {
            runtime_.write16(0x8e141e, views.slot);
            const auto camera = first_car + views.camera_offset;
            const auto band = frame + 4u * sign_extend_16(views.slot);
            const auto previous_rows = runtime_.read16(band + 2);
            runtime_.write16(band, previous_rows);
            runtime_.write16(0x8e14e2, static_cast<u16>(runtime_.read16(0x8e14da) - 1u));

            render_backdrop(viewport, camera, previous_rows);
            render_ground(viewport, camera);
            render_race_scene(viewport, camera);
            const auto bottom = runtime_.read16(0x8e14e2);
            runtime_.write16(band + 2, bottom);
            runtime_.write16(band, xtr_viewport_dirty_extent(previous_rows, bottom));

            viewport += runtime_.read32(0x8e1514);
            runtime_.write32(0x8e1510, viewport);
            const bool next = xtr_next_viewport(&views);
            runtime_.write32(0x8e14d6, first_car + views.camera_offset);
            if (!next) break;
        }
        // The still-compiled display callback expects the device base.
        cpu_.a[6] = 0xdff000;
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void render_backdrop(u32 viewport, u32 camera, u16 previous) {
        const auto width = runtime_.read16(0x8e1428), height = runtime_.read16(0x8e142a);
        const bool panorama = !(runtime_.read16(0x8e143a) & 0x8000u);
        const bool tall = runtime_.read16(0x8e1432) != 0;
        const auto band = xtr_backdrop_band(width, height, previous, runtime_.read16(0x8e14e2),
                                            runtime_.read16(0x8e14da), panorama, tall);
        if (panorama) runtime_.write16(0x8e14e2, band.bottom);
        if (band.clear_bytes) {
            const auto clear = render_bytes(viewport + band.clear_offset, band.clear_bytes, PERM_W);
            std::fill(clear.begin(), clear.end(), XTR_SKY_INDEX);
            if (trace_renderer_) ++backdrop_clears_;
        }
        if (panorama) {
            const bool dense = runtime_.read16(0x8e1430) != 0;
            const auto plot = xtr_panorama_plan(width, runtime_.read16(0x8e14dc), runtime_.read16(camera + 0x8c),
                                                dense, tall);
            const auto dst = render_bytes(viewport, u32(width) * height, PERM_W);
            const auto src = render_bytes(runtime_.read32(0x8e1fc6), xtr_panorama_source_size(plot), PERM_R);
            const auto steps = render_bytes(runtime_.read32(0x911a7a), u32(width) * 4u, PERM_R);
            if (!xtr_panorama_draw(plot, dst.data(), dst.size(), src.data(), src.size(), steps.data()))
                throw FatalError{"XTR panorama columns exceed the viewport", cpu_.pc};
            if (trace_renderer_) {
                ++panorama_draws_;
                tall_panoramas_ += tall;
                dense_panoramas_ += dense;
            }
        }
    }

    void render_ground(u32 viewport, u32 camera) {
        const auto heading = runtime_.read16(camera + 0x8c);
        const auto angle = 0x8e2d7cu + 2u * sign_extend_16(static_cast<u16>(720u - heading));
        const auto pose = xtr_road_view(runtime_.read16(camera + 0x96), runtime_.read16(camera + 0x98),
                                        runtime_.read16(angle), runtime_.read16(angle + 0x168));
        runtime_.write16(0x8e1f3e, pose.tile_x);
        runtime_.write16(0x8e1f40, pose.tile_z);
        runtime_.write16(0x8e1f54, pose.center_x);
        runtime_.write16(0x8e1f56, pose.center_z);
        runtime_.write32(0x911000, pose.direction_x);
        runtime_.write32(0x911004, pose.direction_z);
        const auto width = runtime_.read16(0x8e1428);
        const auto last_row = viewport + u32(width) * runtime_.read16(0x8e142a) - width;
        runtime_.write16(0x8e1f5e, width);
        const auto row_stride = runtime_.read32(0x8e1f5c);
        const bool half_step = runtime_.read16(0x8e1430) != 0;
        const auto lanes = render_bytes(runtime_.read32(0x91089e), u32(width / 2u) * 4u, PERM_R);
        const std::array gaps{
            xtr_road_pair_gap(runtime_.read32(0x910896)), xtr_road_pair_gap(runtime_.read32(0x91089a)),
            xtr_road_pair_gap(runtime_.read32(0x91088e)), xtr_road_pair_gap(runtime_.read32(0x910892)),
        };
        struct TrackTextures { Frontend& frontend; u32 tiles; };
        TrackTextures textures{*this, runtime_.read32(0x8e1fa6)};
        const auto get_texture = [](void *context, int32_t tile) -> const uint8_t* {
            const auto& track = *static_cast<TrackTextures *>(context);
            auto& draw = track.frontend;
            const auto address = draw.runtime_.read32(track.tiles + static_cast<u32>(tile) * 4u);
            return draw.render_bytes(address, 0x4000, PERM_R).data();
        };
        std::array<bool, 3> ready{};
        auto output = last_row;
        for (u32 depth = 0x8e4170;; depth += 8) {
            const auto distance = runtime_.read32(depth);
            if (!xtr_road_has_line(distance)) break;
            XtrRoadLine line;
            if (!xtr_road_project_line(pose, distance, runtime_.read32(depth + 4), width, half_step, &line))
                throw FatalError{"XTR ground perspective divisor is zero", cpu_.pc};
            const unsigned quadrant = ((line.step_z << 2) & 0x8000u ? 2u : 0u) |
                                      (line.step_x >> 31);
            const auto gap = gaps[quadrant];
            if (!gap) throw FatalError{"Unknown XTR ground byte layout", cpu_.pc};
            const size_t layout = gap == 2 ? 0 : gap == 4 ? 1 : 2;
            auto& order = ground_order_[layout];
            if (!ready[layout]) {
                order.resize(width);
                if (!xtr_road_column_order(width, gap, lanes.data(), order.data()))
                    throw FatalError{"XTR ground columns exceed the viewport", cpu_.pc};
                ready[layout] = true;
            }
            const auto row = render_bytes(output, width, PERM_W);
            if (!xtr_road_draw_line(line, width, order.data(), row.data(), get_texture, &textures))
                throw FatalError{"XTR ground step exceeds one texture tile", cpu_.pc};
            output -= row_stride;
            if (trace_renderer_) ++ground_rows_;
        }
        runtime_.write32(0x8e1f58, output);
    }

    void render_race_scene(u32 viewport, u32 view) {
        constexpr u32 vectors = 0x8e2d7c, marker_owner = 0x911a86;
        const XtrScenePoint camera{runtime_.read16(view + 0x96), runtime_.read16(view + 0x98)};
        const XtrScenePoint car_origin{runtime_.read16(view + 0x74), runtime_.read16(view + 0x76)};
        const auto angles = xtr_scene_marker_angles(runtime_.read16(view + 0x60));
        const auto write_marker = [&](u32 target, u16 direction) {
            const auto angle = vectors + sign_extend_16(direction) * 2u;
            const auto marker = xtr_scene_marker(car_origin, {
                runtime_.read16(angle + 0x2d0), runtime_.read16(angle + 0x168),
            });
            runtime_.write16(target, marker.x);
            runtime_.write16(target + 2, marker.z);
        };
        write_marker(0x911a82, angles.second);
        write_marker(0x911a7e, angles.first);
        const auto orientation = vectors + sign_extend_16(static_cast<u16>(720u - runtime_.read16(view + 0x8c))) * 2u;
        const XtrSceneBasis basis{runtime_.read16(orientation), runtime_.read16(orientation + 0x168)};
        race_scene_.clear();
        const auto project = [&](u32 object, XtrScenePoint pos, bool car) {
            XtrSceneProjection projected;
            if (xtr_scene_project(camera, basis, pos, car, &projected))
                race_scene_.push_back({object, projected});
        };
        auto car = 0x8e16dau;
        auto car_counter = static_cast<u16>(runtime_.read16(0x8e1422) - 1u);
        do {
            project(car, {runtime_.read16(car + 0x74), runtime_.read16(car + 0x76)}, true);
            car += 0xe2;
        } while (car_counter--);
        const auto cars = race_scene_.size();

        if (auto last = runtime_.read16(0x9047e8); !(last & 0x8000u)) {
            auto effect = runtime_.read32(0x902352);
            do {
                u16 x;
                while (!(x = runtime_.read16(effect + 2)) || (x & 0x8000u)) effect += 16;
                const auto graphic = runtime_.read32(effect + 8);
                project(effect, xtr_scene_effect_position({x, runtime_.read16(effect + 4)}, {
                    runtime_.read16(graphic), runtime_.read16(graphic + 8),
                }), false);
                effect += 16;
            } while (last--);
        }
        const auto cars_and_effects = race_scene_.size();

        const auto walk_objects = [&](u32 object, u16 last) {
            if (last & 0x8000u) return;
            for (;;) {
                const auto x = runtime_.read16(object + 2);
                const auto owner = x == 0xfffeu ? runtime_.read32(marker_owner) : 0;
                const auto field = x & 0x8000u ? runtime_.read32(0x8e14ba) : 0;
                const auto due = x & 0x8000u ? runtime_.read32(object + 0xc) : 0;
                switch (xtr_scene_slot(x, x == 0xfffeu && owner == runtime_.read32(view + 0x16), field, due)) {
                case XTR_SCENE_END: return;
                case XTR_SCENE_GAP: object += 16; continue;
                case XTR_SCENE_PLACE_MARKER: {
                    const auto marker = runtime_.read16(object + 8) ? 0x911a82u : 0x911a7eu;
                    const auto pos = runtime_.read32(marker);
                    runtime_.write32(object + 2, pos);
                    if (!pos) {
                        runtime_.write16(owner, static_cast<u16>(runtime_.read16(owner) - 1u));
                        break;
                    }
                    runtime_.write32(object + 0xc, runtime_.read32(0x8e14b6));
                    runtime_.write16(object + 8, runtime_.read16(object + 6));
                    runtime_.write16(object + 6, 1);
                    runtime_.write32(marker, 0);
                    continue;
                }
                case XTR_SCENE_WAKE_OBJECT:
                    runtime_.write32(object + 0xc, field);
                    runtime_.write16(object + 2, runtime_.read16(object + 8));
                    runtime_.write16(object + 8, runtime_.read16(object + 6));
                    runtime_.write16(object + 6, 1);
                    continue;
                case XTR_SCENE_PROJECT: project(object, {x, runtime_.read16(object + 4)}, false); break;
                case XTR_SCENE_KEEP: break;
                }
                object += 16;
                if (!last--) return;
            }
        };
        walk_objects(runtime_.read32(0x9047ee), runtime_.read16(0x9047e6));
        walk_objects(runtime_.read32(0x9047ea), runtime_.read16(0x9047e4));
        if (const auto mode = runtime_.read16(0x8dfa70); !(mode & 0x8000u)) {
            const auto owned_list = [&](u32 list) {
                runtime_.write32(marker_owner, list);
                walk_objects(list + 2, runtime_.read16(list));
            };
            if (!mode)
                owned_list(runtime_.read32(view + 0x16));
            else
                for (u32 i = 1; i <= 8; ++i)
                    owned_list(runtime_.read32(0x9032d4 - i * 4u));
        }
        if (trace_renderer_) {
            scene_cars_ += static_cast<unsigned>(cars);
            scene_effects_ += static_cast<unsigned>(cars_and_effects - cars);
            scene_objects_ += static_cast<unsigned>(race_scene_.size() - cars_and_effects);
        }
        xtr_scene_sort(race_scene_.data(), race_scene_.size());
        draw_race_scene(viewport, view);
    }

    void draw_race_scene(u32 viewport, u32 camera) {
        XtrSpriteView view{
            runtime_.read16(0x8e1428), runtime_.read16(0x8e142a), runtime_.read16(0x8e1436),
            runtime_.read16(0x8e1438), runtime_.read16(0x8e14e2),
            runtime_.read16(0x8e1432) != 0, runtime_.read16(0x8e1430) != 0,
        };
        const XtrSpriteArtReader art_ram{
            &runtime_,
            [](void* rt, u32 at) { return static_cast<Runtime*>(rt)->read8(at); },
            [](void* rt, u32 at) { return read_ram16_68020(*static_cast<Runtime*>(rt), at); },
            [](void* rt, u32 at) { return read_ram32_68020(*static_cast<Runtime*>(rt), at); },
        };
        const XtrSpriteArtBanks banks{
            0x8e5e7c, 0x8e157a, runtime_.read32(0x8e1546), 0x90ceda,
            runtime_.read32(0x8e154a), camera, camera == 0x8e1dea,
            (runtime_.read8(0x8e14c1) & 1u) != 0,
        };
        const auto table = runtime_.read32(0x911a7a);
        const auto previous_bottom = view.dirty_bottom;
        for (const auto& entry : race_scene_) {
            const auto sprite = xtr_race_sprite_art(art_ram, banks, entry);
            if (sprite.status == XTR_ART_INVALID_FRAME)
                throw FatalError{"XTR race object frame is outside the original frame range", cpu_.pc};
            if (sprite.status == XTR_ART_SKIP)
                continue;
            auto sprite_pos = xtr_project_sprite(view, sprite.pose);
            if (sprite_pos.visibility == XTR_SPRITE_INVALID_PROJECTION)
                throw FatalError{"XTR projected sprite divisor is zero", cpu_.pc};
            view.dirty_bottom = sprite_pos.dirty_bottom;
            if (sprite_pos.visibility != XTR_SPRITE_VISIBLE)
                continue;
            const auto x = sprite_pos.x;
            auto& draw = sprite_pos.blit;
            draw.before_first_pixel = u32(view.height - sprite_pos.y) * view.width +
                                      sign_extend_16(x & 0xffe0u) +
                                      runtime_.read32(table - 128u + (x & 31u) * 4u);
            draw_sprite_pixels(draw, view, viewport, sprite.pixels, table + u32(x) * 4u);
        }
        if (previous_bottom != view.dirty_bottom)
            runtime_.write16(0x8e14e2, view.dirty_bottom);
    }

    void draw_sprite_pixels(XtrSpriteBlit draw, XtrSpriteView view, u32 viewport, u32 pixels, u32 layout) {
        const auto output = render_bytes(viewport, u32(view.width) * view.height, PERM_W);
        const auto texture = render_bytes(pixels, u32(draw.source_width) * draw.source_height, PERM_R);
        const auto columns = render_bytes(layout, draw.columns * 4u, PERM_R);
        if (const auto result = xtr_draw_sprite(draw, output.data(), output.size(), texture.data(), columns.data());
            result != XTR_SPRITE_OK) {
            if (trace_renderer_)
                std::fprintf(stderr, "Sprite %u room %ux%u source %ux%u draw %ux%u dest %x x %x+%x y %x+%x carry %d mirror %d\n",
                             result, view.width, view.height, draw.source_width, draw.source_height, draw.columns,
                             draw.rows, draw.before_first_pixel, draw.column_phase, draw.column_step,
                             draw.row_phase, draw.row_step, draw.row_carry, draw.mirror);
            throw FatalError{"XTR projected sprite exceeds its draw bounds", cpu_.pc};
        }
        if (trace_renderer_) {
            ++sprites_drawn_;
            sprites_mirrored_ += draw.mirror;
        }
    }

    void race_phase(u32 entry, u32 continuation) {
        push_ram32_68020(runtime_, cpu_, continuation);
        cpu_.pc = entry;
        until(continuation, 1500000);
    }

    void start_race_render_field() {
        const auto ready = runtime_.read16(0x8e14ae);
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | ready;
        sem::logic_flags16(cpu_, ready);
        if (!ready) return;

        runtime_.write16(0x8e14ae, 0);
        sem::logic_flags16(cpu_, 0);
        race_phase(xtr::race_key_entry, 0x91cc42);
        race_phase(0x91cfae, 0x91cc46); // Snapshot the updated camera and cars.
        race_phase(0x90fd08, 0x91cc4c); // Draw the indexed frame.
        cpu_.a[0] = runtime_.read32(0x8e1444);
        push_ram32_68020(runtime_, cpu_, 0x91cc54);
        cpu_.pc = cpu_.a[0]; // Yield the completed chunky field to SDL.
    }

    void resume_after_race_publication() {
        const auto done = runtime_.read16(0x8e1506);
        const auto pending = runtime_.read16(0x91b30a);
        const bool peer = runtime_.read16(0x8e1414) && !runtime_.read16(0x91bf60);
        switch (xtr_race_after_publication(done != 0, pending != 0, peer)) {
        case XTR_FIELD_WAIT:
            sem::logic_flags16(cpu_, done);
            cpu_.pc = xtr::race_field_wait;
            return;
        case XTR_FIELD_LEGACY_FINISH:
            cpu_.pc = 0x91cc64; // Retain unqualified legacy display/link finish path.
            return;
        case XTR_FIELD_RETURN:
            cpu_.d[1] &= 0xffff0000u;
            cpu_.a[0] = runtime_.read32(0x8e1f60);
            const auto status = runtime_.read16(cpu_.a[0] + 0x60);
            sem::cmp16(cpu_, status, 2);
            if (status == 2) {
                runtime_.write16(cpu_.a[0] + 0x60, 0);
                sem::logic_flags16(cpu_, 0);
            }
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return;
        }
    }

    void finish_race_publication() {
        // Preserve the logical ring and the frame-ready handshake without a
        // plane destination or a second, chipset-driven display thread.
        const u16 queued = runtime_.read16(0x902340), drawing = runtime_.read16(0x902342);
        XtrRaceRing ring;
        if (!xtr_race_publish_buffers(queued, drawing, &ring))
            throw FatalError{"invalid XTR race buffer ring", cpu_.pc};
        runtime_.write16(0x8e145c, ring.shown);
        runtime_.write16(0x8e14a6, 0);
        runtime_.write16(0x902342, ring.drawing);
        runtime_.write32(0x902344, runtime_.read32(0x902230 + 4 * ring.drawing));
        runtime_.write16(0x902340, ring.queued);
        cpu_.a[6] = 0xdff000;
        cpu_.pc = runtime_.pop32(cpu_);
    }

    void tick_race_cadence(bool playing) {
        XtrRaceCadence cadence{
            runtime_.read16(0x8e14b0), runtime_.read16(0x8e14ae), runtime_.read16(0x8e14a6),
            runtime_.read16(0x8e14aa), runtime_.read16(0x8e145c), runtime_.read16(0x8e145e),
        };
        const auto cap = runtime_.read16(0x8e14b4);
        const auto before = cadence;
        const auto action = xtr_race_cadence_tick(&cadence, cap, playing);
        runtime_.write16(0x8e14b0, cadence.elapsed);
        if (action == XTR_CADENCE_WAIT_CAP) {
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | cadence.elapsed;
            cpu_.x = before.elapsed == 0xffff;
            sem::cmp16(cpu_, cadence.elapsed, cap);
            return;
        }
        runtime_.write16(0x8e14ae, cadence.ready);
        if (action == XTR_CADENCE_WAIT_DISPLAY) {
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | cadence.busy;
            cpu_.x = before.ready == 0xffff;
            sem::logic_flags16(cpu_, cadence.busy);
            return;
        }
        runtime_.write16(0x8e145e, cadence.latched);
        runtime_.write16(0x8e14a6, cadence.busy);
        if (playing) runtime_.write16(0x8e14aa, cadence.frames);
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | cadence.shown;
        cpu_.d[1] = runtime_.read32(0x902224 + 4u * sign_extend_16(cadence.shown));
        cpu_.x = (playing ? before.frames : before.ready) == 0xffff;
        sem::logic_flags16(cpu_, 0);
    }

    void tick_race_notice_timer() {
        auto timer = runtime_.read16(0x90fa0a);
        sem::logic_flags16(cpu_, timer);
        if (!timer) return;
        const auto action = xtr_race_notice_tick(&timer);
        runtime_.write16(0x90fa0a, timer);
        cpu_.x = false;
        cpu_.d[4] = (cpu_.d[4] & 0xffff0000u) | 6;
        cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | 9;
        cpu_.d[6] = (cpu_.d[6] & 0xffff0000u) | 1;
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | runtime_.read16(0x90fa08);
        const auto phase = timer & 15u;
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | phase;
        if (phase) sem::cmp16(cpu_, phase, 8);
        else sem::logic_flags16(cpu_, 0);
        if (action == XTR_NOTICE_SHOW) race_phase(0x91ca64, 0x91d1aa);
        if (action == XTR_NOTICE_HIDE) race_phase(0x91cad0, 0x91d1b0);
    }

    void poll_live_race_controls() {
        auto remaining = runtime_.read16(0x8e153c);
        sem::sub<16>(cpu_, remaining, 1);
        const bool sample = xtr_race_control_poll(&remaining, runtime_.read16(0x8e153e));
        runtime_.write16(0x8e153c, remaining);
        if (sample) {
            sem::logic_flags16(cpu_, remaining);
            cpu_.a[6] = 0xdff000;
            race_phase(0x911a8a, 0x91d22e);
            const auto linked = runtime_.read16(0x8e1414);
            sem::logic_flags16(cpu_, linked);
            if (linked) {
                cpu_.a[6] = 0xdff000;
                race_phase(0x91bd68, 0x91d240);
            }
        }
    }

    void animate_course_palette() {
        const auto course = runtime_.read32(0x8e1fa2);
        const auto count = runtime_.read16(course + 0xa4);
        if (count > 8)
            throw FatalError{"invalid XTR course palette range count", course + 0xa4};
        if (count) {
            const auto source = runtime_.read32(course + 0x78) + 4u * XTR_COURSE_PALETTE_FIRST;
            const auto* authored = track_memory(source, XTR_COURSE_PALETTE_SIZE * 4);
            for (unsigned i = 0; i < count; ++i) {
                const auto range = runtime_.read32(course + 0x84 + 4u * i);
                const auto bytes = runtime_.read32(course + 0x17a + 4u * i);
                if (xtr_course_palette_tick(track_memory(range, bytes), bytes, authored,
                                           race_palette_.data() + XTR_COURSE_PALETTE_FIRST) == XTR_PALETTE_INVALID)
                    throw FatalError{"invalid XTR course palette animation range", range};
            }
        }
        // The next legacy stage still receives the display base in A6.
        cpu_.a[6] = 0xdff000;
    }

    void animate_course_objects() {
        const auto last = runtime_.read16(0x902348);
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | last;
        if (last & 0x8000u) return; // No prototypes means no course shapes to tick.
        if (last >= 6) throw FatalError{"invalid XTR course prototype count", 0x902348};
        const auto prototypes = runtime_.read32(0x90234a);
        for (unsigned i = 0; i <= last; ++i) {
            const auto object = prototypes + XTR_COURSE_PROTOTYPE_BYTES * i;
            const auto tick = xtr_tick_course_prototype(track_memory(object, XTR_COURSE_PROTOTYPE_BYTES), cpu_.x);
            cpu_.d[0] = (tick.height_register_reset ? 0u : cpu_.d[0] & 0xffff0000u) | tick.height;
            if (tick.secondary_written) cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | tick.secondary_word;
            cpu_.x = tick.carry;
        }

        cpu_.a[0] = runtime_.read32(0x90234e);
        for (unsigned i = 0; i < 6; ++i) {
            cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | (5u - i);
            const auto shape = cpu_.a[1] = runtime_.read32(cpu_.a[0]);
            cpu_.a[0] += 4;
            if (!shape) return;
            const auto tick = xtr_tick_course_shape(track_memory(shape, XTR_COURSE_SHAPE_HEADER_BYTES));
            if (tick.action != XTR_SHAPE_WAIT)
                cpu_.d[0] = (tick.action == XTR_SHAPE_WRAP ? 0u : cpu_.d[0] & 0xffff0000u) | tick.frame;
            cpu_.x = tick.carry;
        }
        cpu_.d[7] |= 0xffffu;
    }

    XtrEffectMemory race_effect_memory() {
        return {
            this,
            [](void* context, u32 address, u32 bytes) {
                return static_cast<Frontend*>(context)->track_memory(address, bytes);
            },
            0x8e2d7c, runtime_.read32(0x8e154a), 0x8e38bc,
        };
    }

    void animate_race_transients() {
        constexpr u32 slots = 0x904484;
        const auto active = runtime_.read16(0x904482);
        if (active & 0x8000u) return;
        const auto memory = race_effect_memory();
        XtrTransientState state{active, runtime_.read16(0x9047e6), 0, 0, 0};
        if (!xtr_tick_transient_effects(memory, &state, track_memory(slots, XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES)))
            throw FatalError{"invalid XTR transient sprite list", slots};
        runtime_.write16(0x904482, state.active_last);
        runtime_.write16(0x9047e6, state.object_last);
        cpu_.a[0] = memory.vectors;
        cpu_.a[1] = slots + XTR_TRANSIENT_BYTES * state.visited;
        cpu_.a[5] = state.last_object;
        cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | state.last_kind;
        cpu_.d[6] |= 0xffffu;
    }

    static constexpr u32 projectile_count = 0x903558, projectile_slots = 0x90355a, projectile_step_end = 0x91891a;

    void expire_race_projectile() {
        const auto previous = runtime_.read16(projectile_count);
        cpu_.a[1] = xtr_retire_projectile(track_memory(cpu_.a[2], XTR_PROJECTILE_BYTES),
                                         track_memory(projectile_count, 2));
        sem::sub<16>(cpu_, previous, 1);
        if (!xtr::spawn_projectile_effect(cpu_, race_effect_memory(), 0x914cfc))
            throw FatalError{"invalid XTR projectile burst list", cpu_.a[2]};
        cpu_.pc = projectile_step_end;
    }

    void finish_projectile_motion(const XtrEffectMemory& memory, const XtrProjectileMove& move) {
        cpu_.a[0] = memory.vectors;
        if (!move.on_course) {
            expire_race_projectile();
            return;
        }
        cpu_.a[1] = read_ram32_68020(runtime_, cpu_.a[2] + 2);
        cpu_.d[0] = (move.x << 16) | (move.x >> 17);
        cpu_.d[1] = (move.z << 16) | (move.z >> 17);
        cpu_.x = (move.z & 0x10000u) != 0;
        sem::logic_flags16(cpu_, static_cast<u16>(cpu_.d[1]));
    }

    void step_race_projectile(const XtrEffectMemory& memory, u8* slot, u16 kind) {
        const auto clock = xtr_tick_projectile_clock(slot);
        sem::sub<16>(cpu_, clock.previous_life, 1);
        if (clock.expired) {
            expire_race_projectile();
            return;
        }
        // The original table aliases several item types to the same motion.
        const auto entry = runtime_.read32(0x918928 + 4u * sign_extend_16(kind));
        switch (entry) {
        case 0x918468:
        case 0x9186b8: {
            const auto move = xtr_move_straight_projectile(memory, slot, entry == 0x918468 ? 122 : 125);
            cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | move.heading;
            finish_projectile_motion(memory, move);
            break;
        }
        case 0x9184b6: {
            cpu_.a[4] = read_ram32_68020(runtime_, cpu_.a[2] + 0x0c);
            const auto move = xtr_tick_homing_projectile(memory, slot, runtime_.read16(0x8e1540));
            cpu_.d[3] = (cpu_.d[3] & 0xffff0000u) | move.heading;
            finish_projectile_motion(memory, move);
            break;
        }
        case 0x9185f6:
            xtr_roll_waypoint_cue(track_memory(0x91cd88, 4), track_memory(0x9202b0, 1));
            [[fallthrough]];
        case 0x91860a:
            xtr_tick_waypoint_projectile(memory, slot, runtime_.read32(0x8e1fbe), runtime_.read16(0x8e1f9e));
            break;
        case 0x918706:
            xtr_flash_projectile(memory, slot, runtime_.read16(0x8e14c4), 0x9076b4, 0x9077d6);
            break;
        case 0x918734:
        case 0x91876e:
        case 0x9187a8:
            cpu_.a[4] = read_ram32_68020(runtime_, cpu_.a[2] + 0x1e);
            xtr_tick_car_effect(memory, slot, track_memory(projectile_count, 2), 0x8e1592, entry != 0x9187a8);
            break;
        case 0x9187d0:
        case 0x918844: {
            const bool moving = entry == 0x918844;
            const auto arc = xtr_tick_ballistic_projectile(memory, slot, track_memory(projectile_count, 2), moving);
            cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | arc.move.heading;
            finish_projectile_motion(memory, arc.move);
            if (moving && arc.landed) {
                cpu_.d[4] = (cpu_.d[4] & 0xffff0000u) | arc.height;
                if (!xtr::land_moving_projectile(cpu_, memory))
                    throw FatalError{"invalid XTR projectile landing list", cpu_.a[2]};
            }
            break;
        }
        case projectile_step_end:
            break;
        default:
            throw FatalError{"invalid XTR projectile kind", cpu_.a[2]};
        }
    }

    void animate_race_projectiles() {
        const auto active = runtime_.read16(projectile_count);
        cpu_.d[6] = (cpu_.d[6] & 0xffff0000u) | active;
        sem::logic_flags16(cpu_, active);
        if (!(active & 0x8000u)) {
            const auto memory = race_effect_memory();
            auto* const slots = track_memory(projectile_slots, XTR_PROJECTILE_SLOTS * XTR_PROJECTILE_BYTES);
            XtrProjectileScan scan{0, active + 1u};
            for (;;) {
                const int index = xtr_next_projectile(&scan, slots);
                if (index == XTR_PROJECTILES_DONE) break;
                if (index == XTR_PROJECTILES_INVALID) throw FatalError{"invalid XTR projectile list", projectile_slots};
                const auto offset = static_cast<unsigned>(index) * XTR_PROJECTILE_BYTES;
                cpu_.a[2] = projectile_slots + offset;
                const auto kind = runtime_.read16(cpu_.a[2]);
                cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | kind;
                cpu_.d[6] = (cpu_.d[6] & 0xffff0000u) | scan.remaining;
                step_race_projectile(memory, slots + offset, kind);
            }
            cpu_.d[6] |= 0xffffu;
        }
        animate_race_dust();
    }

    void animate_race_dust() {
        constexpr u32 address = 0x902372;
        if (!xtr_tick_race_dust(track_memory(address, XTR_DUST_CARS * XTR_DUST_BANK_BYTES),
                               runtime_.read32(0x8e14b6), runtime_.read16(0x8e14c4)))
            throw FatalError{"invalid XTR wheel and surface particle list", address};
        if (!runtime_.read16(0x8e1540)) {
            for (const u32 alias : {0x905370u, 0x905394u}) {
                const auto shape = runtime_.read32(alias);
                xtr_tick_course_shape(track_memory(shape, XTR_COURSE_SHAPE_HEADER_BYTES));
            }
        }
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void update_race_simulation() {
        const auto paused = runtime_.read16(0x8e151c);
        const bool playing = paused != 1;
        // Reserve the same scratch save area while calling the remaining
        // translated rules. SDL supplies fields, not an Amiga interrupt.
        for (int i = 5; i >= 0; --i) push_ram32_68020(runtime_, cpu_, cpu_.a[i]);
        for (int i = 7; i >= 1; --i) push_ram32_68020(runtime_, cpu_, cpu_.d[i]);
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | paused;
        sem::cmp16(cpu_, paused, 1);

        if (playing) {
            cpu_.d[1] = 1;
            tick_race_cadence(true);
            const auto phase = runtime_.read16(0x90ecc4);
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | phase;
            sem::cmp16(cpu_, phase, 0xfffd);
            if (phase != 0xfffd)
                race_phase(0x91c726, 0x91d16c);
            animate_course_palette();
            race_phase(xtr::race_hud_entry, 0x91d174);
            tick_race_notice_timer();

            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | 3;
            sem::logic_flags16(cpu_, 3);
            race_phase(0x91cd50, 0x91d1b8);
            const auto draw = static_cast<u16>(cpu_.d[0]);
            if (!draw)
                runtime_.write32(0x8e14c2, sem::add<32>(cpu_, runtime_.read32(0x8e14c2), 1));
            if (static_cast<std::int16_t>(draw) < 3)
                runtime_.write32(0x8e14c6, sem::add<32>(cpu_, runtime_.read32(0x8e14c6), 1));
            draw_race_effect_slot();
            animate_course_objects();
            animate_race_transients();
            race_phase(0x91841c, 0x91d210); // Projectile and dust effects.
            poll_live_race_controls();
            cpu_.d[6] = runtime_.read32(0x912c26);
            sem::logic_flags32(cpu_, cpu_.d[6]);
            race_phase(0x913548, 0x91d24c);

            const auto start = runtime_.read16(0x90ecc4);
            sem::logic_flags16(cpu_, start);
            if (static_cast<std::int16_t>(start) > 0)
                race_phase(0x91c926, 0x91d258);
            else
                race_phase(0x915224, 0x91d260); // Car and AI simulation.
            tick_race_results();
            cpu_.a[6] = 0xdff000;
            race_phase(0x91fdb6, 0x91d434);
            race_phase(0x91ddb6, 0x91d438);
        } else {
            const auto debounce = runtime_.read16(0x912c18);
            sem::logic_flags16(cpu_, debounce);
            if (debounce) runtime_.write16(0x912c18, sem::sub<16>(cpu_, debounce, 1));
            cpu_.d[1] = 0;
            tick_race_cadence(false);
            const auto linked = runtime_.read16(0x8e1414);
            sem::logic_flags16(cpu_, linked);
            if (linked) {
                cpu_.a[6] = 0xdff000;
                race_phase(0x91be8e, 0x91d476);
            }
            race_phase(0x91fdb6, 0x91d47c); // Keep sound advancing while the race is paused.
        }
        for (unsigned i = 1; i < 8; ++i) cpu_.d[i] = pop_ram32_68020(runtime_, cpu_);
        for (unsigned i = 0; i < 6; ++i) cpu_.a[i] = pop_ram32_68020(runtime_, cpu_);
    }

    void advance_race(u8 controls) {
        if (cpu_.pc == xtr::race_publish) finish_race_publication();
        const bool fire = controls & 16;
        if (!fire) awaiting_race_release_ = false;
        race_input_.set(controls & 4, controls & 8, controls & 1, controls & 2,
                        fire && !awaiting_race_release_);
        xtr_publish_race_keyboard(race_effect_memory(), input_.key, XTR_CONTROL_KEYS, (controls & escape_key) != 0);
        const auto foreground = cpu_;
        cpu_.pc = 0x91d144;
        cpu_.a[6] = 0xdff000;
        update_race_simulation();
        cpu_ = foreground;
        for (unsigned limit = 1000000; cpu_.pc != xtr::race_publish; --limit) {
            if (!race_started_ && tick_boundary()) return;
            if (cpu_.pc == xtr::race_field_wait && !runtime_.read16(0x8e14ae)) return;
            if (!limit) throw FatalError{"XTR Race did not reach a frame boundary", cpu_.pc};
            step();
        }
        acquire_race_frame();
    }

    void poll_race_key() {
        const auto target = xtr::read_race_key(cpu_, race_effect_memory(), race_input_.joystick, race_input_.fire);
        cpu_.pc = target ? target : pop_ram32_68020(runtime_, cpu_);
    }

    std::array<u32, 3> invalidate_race_background(u16 last_row) {
        std::array<u32, 3> cursors{};
        for (unsigned i = 0; i < cursors.size(); ++i) {
            const auto buffer = runtime_.read32(0x902230 + i * 4);
            cursors[i] = buffer - 8;
            for (unsigned offset = 2; offset <= 8; offset += 2)
                runtime_.write16(buffer - offset, last_row);
        }
        return cursors;
    }

    void rebuild_road_projection() {
        constexpr u32 table = 0x8e4170;
        const auto horizon = runtime_.read16(0x8e1438);
        const auto width = runtime_.read16(0x8e1428);
        const auto height = runtime_.read16(0x8e142a);
        const auto tall = runtime_.read16(0x8e1432) != 0;
        std::array<XtrProjectionRow, XTR_PROJECTION_MAX_HORIZON> rows;
        XtrHorizonProjection projection;
        if (!xtr_rebuild_road_projection(runtime_.read16(0x8e1436), horizon, tall, width,
                                         height, rows.data(), &projection))
            throw FatalError{"invalid XTR road projection dimensions", 0x918ba0};
        for (unsigned i = 0; i < horizon - 1u; ++i) {
            runtime_.write32(table + i * 8u, rows[i].distance);
            runtime_.write32(table + i * 8u + 4u, rows[i].reciprocal);
        }
        const auto end = table + (horizon - 1u) * 8u;
        runtime_.write32(end, XTR_PROJECTION_END);
        runtime_.write16(0x8e14da, projection.road_rows);
        runtime_.write16(0x8e14dc, projection.sky_rows);
        runtime_.write32(0x8e14de, projection.cutoff_offset);
        const auto cursors = invalidate_race_background(projection.last_row);

        // Retain the original routine's scratch registers at translated call sites.
        const auto cutoff = projection.road_rows == horizon - 1u ? u32(XTR_PROJECTION_END)
                                                                  : rows[projection.road_rows].distance;
        cpu_.a[0] = cursors[0];
        cpu_.a[1] = cursors[1];
        cpu_.a[2] = cursors[2];
        cpu_.a[3] = table + (projection.road_rows + 1u) * 8u;
        cpu_.d[0] = projection.road_rows;
        cpu_.d[1] = (cutoff & 0xffff0000u) | projection.last_row;
        cpu_.d[2] = width;
        cpu_.d[3] = projection.cutoff_offset;
        cpu_.d[4] = rows[horizon - 2u].distance;
        cpu_.d[7] |= 0xffffu;
        cpu_.x = false;
        sem::logic_flags16(cpu_, projection.last_row);
    }

    void dispatch_pause_option(u32 table) {
        const auto memory = race_effect_memory();
        u16 row;
        const auto handler = xtr_pause_option(memory, table, &row);
        if (handler == XTR_PAUSE_TOGGLE || handler == XTR_PAUSE_EXIT) {
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | row;
            cpu_.a[0] = handler;
            sem::logic_flags32(cpu_, handler);
            cpu_.pc = handler;
            return;
        }
        if (handler && xtr_change_pause_option(memory, handler) == XTR_PAUSE_REPROJECT)
            rebuild_road_projection();
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void toggle_pause() {
        const auto change = xtr_toggle_pause(race_effect_memory());
        if (change.action == XTR_PAUSE_NO_CHANGE) {
            sem::logic_flags16(cpu_, change.edge);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return;
        }
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | change.active;
        if (change.action == XTR_PAUSE_OPEN) {
            cpu_.pc = xtr::pause_open_entry;
        } else {
            // The SDL field is already settled. There is no raster interrupt
            // to poll or copper pointer to install before returning to play.
            cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | runtime_.read16(0x91b30a);
            cpu_.pc = xtr::pause_colors_entry;
        }
    }

    void call(u32 target) {
        const auto pc = cpu_.pc;
        runtime_.push32(cpu_, native_return);
        cpu_.pc = target;
        until(native_return);
        cpu_.pc = pc;
    }

    void until(u32 target, unsigned limit = 500000) {
        while (cpu_.pc != target) {
            if (!limit--) throw FatalError{"FrontEnd did not reach the next tick boundary", cpu_.pc};
            step();
        }
    }

    void library_service(u32 function) {
        if (cpu_.a[6] != xtr::FrontendServices::racing_library)
            throw FatalError{"invalid FrontEnd library handle", cpu_.pc};
        const auto caller = runtime_.read32(cpu_.a[7]);
        cpu_.pc = function;
        until(caller, 12000000);
    }

    struct TrackChunkBridge {
        Frontend& frontend;
        std::vector<u8> named_asset;
    };

    u8* track_memory(u32 address, u32 bytes) {
        for (const auto& region : ram_.regions())
            if (!region.device && (region.perms & PERM_RW) == PERM_RW &&
                address >= region.start && address - region.start < region.size &&
                bytes <= region.size - (address - region.start))
                return ram_.host_ptr(address);
        throw FatalError{"track loader buffer is outside RAM", address};
    }

    XtrTrackDecode course_decoder(TrackChunkBridge& bridge, u32 library, u8* header = nullptr) {
        const auto descriptor = runtime_.read32(library + 0x518);
        return {
            &bridge,
            [](void* context, u32 bytes) {
                return static_cast<TrackChunkBridge*>(context)->frontend.services_->allocate_track_chunk(bytes);
            },
            [](void* context, u32 address, u32 bytes) {
                return static_cast<TrackChunkBridge*>(context)->frontend.track_memory(address, bytes);
            },
            [](void* context, const char* name, XtrTrackAsset* asset) {
                auto& bridge = *static_cast<TrackChunkBridge*>(context);
                bridge.named_asset = bridge.frontend.services_->read_data_asset(name, 0x9fbe10, true);
                *asset = {bridge.named_asset.data(), bridge.named_asset.size()};
                return !bridge.named_asset.empty();
            },
            track_memory(descriptor, XTR_TRACK_DESCRIPTOR_BYTES), header,
            track_memory(library + 0x418, XTR_TRACK_TILES_NAME_BYTES),
            track_memory(library + 0x4f8, XTR_TRACK_SOUND_NAME_BYTES), runtime_.read32(library + 0x51c),
        };
    }

    XtrCourseError decode_course_asset(const std::string& path, XtrTrackDecode& decode, bool sound) {
        const auto bytes = services_->read_data_asset(path, 0x9fbe10, true);
        if (bytes.empty()) return sound ? XTR_COURSE_RESOURCE_MISSING : XTR_COURSE_MISSING;

        // Keep the original temporary file allocation footprint while
        // translated callers share the arena. C reads the host span directly.
        const auto size = static_cast<u32>(bytes.size());
        using Pool = xtr::FrontendServices::TrackPool;
        const auto data = services_->allocate_track_chunk(size, sound ? Pool::fast : Pool::reverse_fast);
        const auto file = data ? services_->allocate_track_chunk(12) : 0;
        const XtrTrackAsset asset{bytes.data(), size};
        auto status = sound ? XTR_COURSE_RESOURCE_MISSING : XTR_COURSE_MISSING;
        if (file) {
            status = sound ? xtr_load_track_sound(&decode, asset, [](void* context, u32 bytes) {
                return static_cast<TrackChunkBridge*>(context)->frontend.services_->allocate_track_chunk(bytes, Pool::samples);
            }) : xtr_load_track_file(&decode, asset);
        }
        auto scratch = cpu_;
        if (data) services_->release_chunk(scratch, data, size);
        if (file) services_->release_chunk(scratch, file, 12);
        return status;
    }

    u32 course_library() const {
        if (cpu_.a[6] != xtr::FrontendServices::racing_library)
            throw FatalError{"invalid FrontEnd library handle", cpu_.pc};
        return cpu_.a[6];
    }

    void return_course_result(u32 result) {
        cpu_.d[0] = result;
        sem::logic_flags32(cpu_, result);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void open_course() {
        const auto library = course_library();
        runtime_.write32(library + 0x35c, XTR_COURSE_OK);
        runtime_.write8(library + 0x4f8, 0);
        const auto margin = cpu_.d[0] << 9;
        runtime_.write32(library + 0x51c, margin);
        auto name = services_->track_resource_name(cpu_.a[0]);
        if (name.empty()) {
            runtime_.write32(library + 0x35c, XTR_COURSE_MISSING);
            return return_course_result(0);
        }
        if (name.size() < 4 || name[name.size() - 4] != '.' ||
            (name[name.size() - 3] | 32) != 't' || (name[name.size() - 2] | 32) != 'r' ||
            (name.back() | 32) != 'k')
            name += ".trk";

        const auto descriptor = services_->allocate_track_chunk(XTR_TRACK_DESCRIPTOR_BYTES);
        runtime_.write32(library + 0x518, descriptor);
        if (!descriptor) {
            runtime_.write32(library + 0x35c, XTR_COURSE_NO_MEMORY);
            return return_course_result(0);
        }
        std::array<u8, XTR_TRACK_HEADER_BYTES> header{};
        TrackChunkBridge bridge{*this, {}};
        auto decode = course_decoder(bridge, library, header.data());
        const auto status = decode_course_asset("Tracks/" + name, decode, false);
        runtime_.write32(library + 0x35c, status);
        if (status != XTR_COURSE_OK) drop_course(library, descriptor);
        return_course_result(status == XTR_COURSE_OK ? descriptor : 0);
    }

    void load_course_sound() {
        const auto library = course_library();
        const auto name = services_->track_resource_name(cpu_.a[0]);
        TrackChunkBridge bridge{*this, {}};
        auto decode = course_decoder(bridge, library);
        const auto status = decode_course_asset("Sounds/" + name + ".Sfx", decode, true);
        if (status != XTR_COURSE_OK) runtime_.write32(library + 0x35c, status);
        cpu_.a[6] = xtr::FrontendServices::exec_base;
        return_course_result(runtime_.read32(library + 0x35c) == XTR_COURSE_OK);
    }

    bool load_course_tiles(u32 library) {
        TrackChunkBridge bridge{*this, {}};
        auto decode = course_decoder(bridge, library);
        const auto result = xtr_load_track_tiles(&decode);
        if (result == XTR_TRACK_SHORT_READ)
            throw FatalError{"XTR course tile identifier exceeds its lookup table", cpu_.pc};
        if (result == XTR_TRACK_ALLOCATION_FAILED) runtime_.write32(library + 0x35c, 4);
        return result == XTR_TRACK_DECODED;
    }

    void load_track_tiles() {
        cpu_.d[0] = load_course_tiles(cpu_.a[6]);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void drop_course(u32 library, u32 descriptor) {
        xtr_release_track_chunks(track_memory(descriptor, XTR_TRACK_DESCRIPTOR_BYTES),
            runtime_.read32(library + 0x51c), [](void* context, u32 address, u32 bytes) {
                auto& front = *static_cast<Frontend*>(context);
                front.services_->release_chunk(front.cpu_, address, bytes);
            }, this);
        services_->release_chunk(cpu_, descriptor, XTR_TRACK_DESCRIPTOR_BYTES);
        runtime_.write32(library + 0x518, 0);
    }

    void release_track_chunks() {
        const auto library = cpu_.a[6];
        const auto descriptor = runtime_.read32(library + 0x518);
        cpu_.d[0] = descriptor;
        sem::logic_flags32(cpu_, descriptor);
        if (descriptor) {
            sem::cmp32(cpu_, cpu_.a[0], descriptor);
            if (cpu_.z) {
                drop_course(library, descriptor);
                sem::logic_flags32(cpu_, 0);
            }
        }
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void step() {
        try {
            if (!native() && !services_->handle(cpu_)) {
                if (trace_translated_) ++translated_blocks_[cpu_.pc];
                runtime_.step_block(cpu_);
            }
        } catch (const GuestFault&) {
            std::fprintf(stderr, "Guest PC $%08x (instruction $%08x)\n", cpu_.pc, runtime_.insn_pc());
            throw;
        } catch (const FatalError&) {
            std::fprintf(stderr, "Guest PC $%08x, last instruction $%08x, return $%08x, A0 $%08x, D0 $%08x\n",
                         cpu_.pc, runtime_.insn_pc(), ram_.peek32(cpu_.a[7]), cpu_.a[0], cpu_.d[0]);
            throw;
        }
    }

    void tick_launch_boost() {
        const auto car = cpu_.a[4];
        const auto old_ticks = runtime_.read16(car + 8);
        XtrLaunchInput input{runtime_.read16(car + 4), 0, old_ticks};
        const bool active = xtr_launch_boost_tick(&input);
        sem::sub<16>(cpu_, old_ticks, 1);
        runtime_.write16(car + 8, input.timer);
        if (!active) {
            runtime_.write16(car + 4, input.mode);
            sem::logic_flags16(cpu_, input.mode);
        }
        cpu_.pc = 0x916704;
    }

    void tick_race_clock() {
        XtrRaceClock clock{runtime_.read32(0x8e14ca), runtime_.read16(0x8e14ac),
                           runtime_.read16(0x8e14aa), runtime_.read16(0x8e14a8),
                           runtime_.read16(0x912c14)};
        const auto old_field = clock.field_in_second;
        const auto old_cooldown = clock.input_cooldown;
        xtr_race_clock_tick(&clock);
        runtime_.write32(0x8e14ca, clock.fields);
        runtime_.write16(0x8e14ac, clock.field_in_second);
        if (old_field == 49) {
            runtime_.write16(0x8e14a8, clock.frames_last_second);
            runtime_.write16(0x8e14aa, clock.frames_this_second);
        }
        sem::add<16>(cpu_, old_field, 1);
        sem::logic_flags16(cpu_, old_cooldown);
        if (!cpu_.n) {
            runtime_.write16(0x912c14, clock.input_cooldown);
            sem::sub<16>(cpu_, old_cooldown, 1);
        }
        cpu_.pc = runtime_.pop32(cpu_);
    }

    void tick_countdown() {
        const auto phase = static_cast<std::int16_t>(cpu_.d[0]);
        if (phase < -2 || phase > 5)
            throw FatalError{"invalid XTR countdown phase", cpu_.pc};
        const auto old_ticks = runtime_.read16(0x90ecc6);
        const auto old_y = runtime_.read32(0x91b722);
        const auto old_extra_y = runtime_.read8(0x91b726);
        XtrCountdown countdown{phase, old_ticks, old_y, old_extra_y};
        const auto update = xtr_countdown_tick(&countdown);

        // Maintain the caller's 68k state while this part of the IRQ still
        // has translated callers. C owns the signal phases, durations and cues.
        cpu_.a[0] = runtime_.read32(0x91c738 + 4 * phase);
        if (phase == 4 || phase < 0) {
            if (phase == -1) sem::sub<32>(cpu_, old_y, 0x01010101);
            else sem::add<32>(cpu_, old_y, 0x01010101);
            runtime_.write32(0x91b722, countdown.light_y);
            if (phase == -2) {
                sem::add<8>(cpu_, old_extra_y, 1);
                runtime_.write8(0x91b726, countdown.extra_light_y);
            }
            call(0x91b634);
            sem::cmp<32>(cpu_, countdown.light_y, phase == -1 ? 0x20202020 : 0x40404040);
        } else {
            sem::sub<16>(cpu_, old_ticks, 1);
            runtime_.write16(0x90ecc6, static_cast<u16>(old_ticks - 1u));
        }
        if (countdown.phase != phase) {
            runtime_.write16(0x90ecc4, static_cast<u16>(countdown.phase));
            sem::logic_flags16(cpu_, static_cast<u16>(countdown.phase));
        }
        switch (update.action) {
        case XTR_COUNTDOWN_INSTALL_LIGHTS:
            cpu_.pc = xtr::install_start_palette;
            return;
        case XTR_COUNTDOWN_SHOW_SIGNAL:
            runtime_.write16(0x90ecc6, countdown.ticks);
            cpu_.d[0] = update.signal;
            sem::logic_flags<32>(cpu_, update.signal);
            call(xtr::show_start_signal);
            if (countdown.phase == 0) {
                sem::logic_flags16(cpu_, runtime_.read16(0x8e1410));
                if (!cpu_.z) call(0x91fcfa);
            }
            cpu_.d[0] = (cpu_.d[0] & 0xffffff00u) | update.cue;
            sem::logic_flags<8>(cpu_, update.cue);
            cpu_.pc = xtr::broadcast_start_cue;
            return;
        case XTR_COUNTDOWN_RESTORE_LIGHTS:
            cpu_.pc = xtr::restore_start_palette;
            return;
        default:
            cpu_.pc = runtime_.pop32(cpu_);
        }
    }

    void redraw_track_picker() {
        xtr_track_picker_name(menu_memory(), paint_preview_line, this);
        if (!art_.glyph('<', 3, 3, 2) || !art_.glyph('>', 28, 3, 2))
            throw FatalError{"invalid track picker arrow", XTR_PICKER_SELECTED};
        print_preview_record();
    }

    void open_track_picker() {
        if (runtime_.read8(0x87645e)) call(0x86d558); // Original removable-media service.
        const auto query = xtr_track_picker_query(menu_memory());
        cpu_.d[0] = XTR_PICKER_ENTRY_BYTES;
        cpu_.d[1] = query.kind;
        cpu_.d[2] = query.rule;
        cpu_.d[3] = query.filter;
        cpu_.a[0] = XTR_PICKER_CATALOGUE;
        cpu_.a[1] = XTR_PICKER_CATALOGUE_SCRATCH;
        call(0x9fb1ba);
        const auto count = static_cast<u16>(cpu_.d[0]);
        xtr_track_picker_loaded(menu_memory(), count);
        if (!count) {
            if (runtime_.read8(0x87645e)) call(0x86d69c);
            call(0x86c674);
            return;
        }

        art_.background(xtr::FrontendArt::Scene::TrackPicker);
        call(0x86c674);
        xtr_track_picker_header(paint_preview_line, this);
        redraw_track_picker();
        xtr_track_picker_activate(menu_memory());
        sem::logic_flags32(cpu_, 0xe854);
    }

    void close_track_picker() {
        xtr_track_picker_finish(menu_memory());
        cpu_.a[0] = 0x8785f2;
        if (runtime_.read8(0x87863c)) call(0x86e12c); // Original link service.
        xtr_preview_leave(menu_memory());
        sem::logic_flags32(cpu_, 0);
        call(0x86c674);
    }

    void tick_track_picker() {
        XtrTrackPicker picker{runtime_.read16(XTR_PICKER_SELECTED), runtime_.read16(XTR_PICKER_COUNT),
                              runtime_.read16(XTR_PICKER_INPUT_COOLDOWN), runtime_.read32(0x878b32),
                              runtime_.read32(0x878b36)};
        const auto old_selection = picker.selected;
        sem::logic_flags16(cpu_, picker.cooldown);
        const auto action = xtr_track_picker_tick(&picker);
        if (action == XTR_PICKER_LOCKED) return;

        cpu_.d[0] = picker.primary;
        sem::logic_flags32(cpu_, cpu_.d[0]);
        if (action == XTR_PICKER_INFO) {
            cpu_.z = false;
            show_course_layout();
            return;
        }
        if (action == XTR_PICKER_NONE || action == XTR_PICKER_CONFIRM_SECONDARY) {
            cpu_.d[0] = picker.secondary;
            sem::logic_flags32(cpu_, cpu_.d[0]);
            if (action == XTR_PICKER_NONE) {
                cpu_.z = true;
                return;
            }
        }
        runtime_.write16(XTR_PICKER_INPUT_COOLDOWN, picker.cooldown);
        sem::logic_flags16(cpu_, picker.cooldown);
        if (action == XTR_PICKER_CANCEL)
            runtime_.write8(0x87856a, 0xff);
        if (action == XTR_PICKER_CANCEL || action == XTR_PICKER_CONFIRM_PRIMARY ||
            action == XTR_PICKER_CONFIRM_SECONDARY) {
            runtime_.write8(XTR_PICKER_DONE, 0xff);
            return;
        }
        // Match the old input callback's word register and flag effects.
        if (action == XTR_PICKER_WRAP_LEFT || action == XTR_PICKER_RIGHT || action == XTR_PICKER_WRAP_RIGHT) {
            const auto last = sem::sub<16>(cpu_, picker.count, 1);
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | last;
            if (action != XTR_PICKER_WRAP_LEFT) sem::cmp16(cpu_, last, old_selection);
        }
        if (action == XTR_PICKER_LEFT) sem::sub<16>(cpu_, old_selection, 1);
        else if (action == XTR_PICKER_RIGHT) sem::add<16>(cpu_, old_selection, 1);
        else sem::logic_flags16(cpu_, picker.selected);
        runtime_.write16(XTR_PICKER_SELECTED, picker.selected);
        redraw_track_picker();
    }

    void assign_race_standings() {
        xtr_assign_race_places(race_effect_memory());
    }

    void return_from_standings(bool single_check) {
        if (trace_standings_) ++standings_updates_;
        if (single_check && runtime_.read16(0x8e1422) == 1) {
            runtime_.write16(0x8e1784, 0);
            runtime_.write16(0x8e177c, 12);
        } else {
            assign_race_standings();
        }
        cpu_.a[6] = 0xdff000;
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    template<class Function>
    void with_race_notice_registers(Function notice) {
        const auto saved = cpu_;
        notice();
        cpu_ = saved;
    }

    u16 race_notice_player(u32 car) {
        const auto rank = runtime_.read16(car + 0x32);
        return runtime_.read16(0x8e1416) ? static_cast<u16>(rank - runtime_.read16(0x8e1418)) : rank;
    }

    void race_sound_for_all_cars(u8 effect) {
        for (u32 car = 0x8e16da; car < 0x8e1dea; car += 0xe2)
            runtime_.write8(car + 0xb4, effect);
    }

    void show_race_finish(u32 car) {
        const auto cue = xtr_finish_cue(runtime_.read16(car + 0xaa), runtime_.read16(0x8e1540) == 1);
        const auto player = race_notice_player(car);
        with_race_notice_registers([&] {
            cpu_.d[4] = cue.icon;
            cpu_.d[5] = cue.text;
            cpu_.d[6] = cue.style;
            cpu_.d[7] = player;
            call(0x91cb38);
            runtime_.write8(0x91b722 + sign_extend_16(player), 0x80);
            call(0x91ca64);
            call(0x91b634);
        });
    }

    void show_race_lap_record(u32 car) {
        if (runtime_.read8(0x9202b0) != 0x1c) {
            runtime_.write8(0x9202b0, 0x13);
            race_sound_for_all_cars(0x13);
        }
        with_race_notice_registers([&] { call(0x917fde); });
        if (!runtime_.read16(car + 0x1a) || runtime_.read16(car + 0xb2)) return;
        const auto player = race_notice_player(car);
        with_race_notice_registers([&] {
            if (runtime_.read16(0x90fa0a)) {
                cpu_.d[7] = runtime_.read16(0x90fa08);
                call(0x91cad0);
            }
            runtime_.write16(0x90fa08, player);
            runtime_.write16(0x90fa0a, 0x180);
            cpu_.d[4] = 6;
            cpu_.d[5] = 9;
            cpu_.d[6] = 1;
            cpu_.d[7] = player;
            call(0x91ca64);
        });
    }

    void complete_course_lap(u32 car, bool alone, u16 next_timer_if_first_lap) {
        const auto limit = runtime_.read16(0x8e1522);
        const bool human = runtime_.read16(car + 2) != 0;
        const auto advance = xtr_advance_lap(runtime_.read16(car + 0xa2), limit, alone, human);
        if (trace_standings_) ++completed_laps_;
        if (advance.finish == XTR_OPPONENT_FINISH) {
            runtime_.write16(car + 0xb2, 1);
        } else if (advance.finish == XTR_HUMAN_FINISH) {
            if (trace_standings_) ++human_finishes_;
            runtime_.write16(car + 0xb2, 0xffff);
            const auto finished = static_cast<u16>(runtime_.read16(0x90fa0c) + 1u);
            runtime_.write16(0x90fa0c, finished);
            next_timer_if_first_lap = static_cast<u16>(runtime_.read16(0x8e1418) + runtime_.read16(0x8e141a));
            if (finished == next_timer_if_first_lap) {
                runtime_.write16(0x90fa0e, 200);
                runtime_.write16(0x90fa10, 1);
            }
            if (runtime_.read16(car + 0x1a))
                show_race_finish(car);
        }
        if (runtime_.read16(0x90fb22) && human && !runtime_.read16(car + 0x2c)) {
            runtime_.write16(car + 0x20, 6);
            runtime_.write16(car + 0x2c, 6);
        }
        auto next_timer = next_timer_if_first_lap;
        if (advance.lap != 1) {
            if (advance.lap == limit && human && !(runtime_.read16(0x90fa16) & 0x8000u)) {
                runtime_.write16(0x90fa16, 0xffff);
                runtime_.write8(0x9202b0, 0x1c);
                with_race_notice_registers([&] { call(0x91fd88); });
                race_sound_for_all_cars(0x1c);
            }
            const auto elapsed = runtime_.read16(car + 0x9a);
            const auto record = xtr_lap_record(elapsed, runtime_.read16(car + 0x9c), runtime_.read16(0x8e1520), human);
            next_timer = record.recorded_ticks;
            if (record.decision == XTR_LAP_PERSONAL_BEST || record.decision == XTR_LAP_RACE_BEST)
                runtime_.write16(car + 0x9c, record.recorded_ticks);
            if (record.decision == XTR_LAP_RACE_BEST) {
                runtime_.write16(0x8e1520, record.recorded_ticks);
                show_race_lap_record(car);
            }
        }
        runtime_.write16(car + 0xa2, advance.lap);
        runtime_.write16(car + 0x9a, runtime_.read16(car + 0xb2) ? next_timer : 0);
    }

    XtrCheckpointGate read_course_checkpoint(u32 gates, u16 index) {
        const auto address = gates + 8u * sign_extend_16(static_cast<u16>(index * 2u));
        return {
            {runtime_.read16(address), runtime_.read16(address + 2)},
            {runtime_.read16(address + 6), runtime_.read16(address + 8)},
            {runtime_.read16(address + 0xa), runtime_.read16(address + 0xc)},
            runtime_.read16(address + 0xe),
        };
    }

    void write_car_progress(u32 car, u16 id, u16 progress) {
        const auto place = static_cast<u16>(runtime_.read16(car + 0xaa) - 1u);
        runtime_.write32(0x8e1efa + 4u * sign_extend_16(place), u32(id) << 16 | progress);
    }

    void update_course_progress(u32 car, u16 id, u32 gates, u16 count, bool alone) {
        if (runtime_.read16(car + 4) == 21 || (runtime_.read16(car + 0xb2) & 0x8000u))
            return;
        const XtrCoursePoint position{static_cast<u16>(runtime_.read16(car + 0x6c) >> 1),
                                     static_cast<u16>(runtime_.read16(car + 0x70) >> 1)};
        auto checkpoint = runtime_.read16(car + 0xae);
        auto reversing = (runtime_.read16(car + 0xb0) & 0x8000u) != 0;
        const auto gate = read_course_checkpoint(gates, checkpoint);
        if (xtr_passes_checkpoint(gate, position, false)) {
            if (trace_standings_) ++forward_gates_;
            const auto step = xtr_next_checkpoint(checkpoint, count, reversing);
            if (step.clear_reverse) {
                runtime_.write16(car + 0xb0, 0);
                reversing = false;
            } else if (step.lap) {
                const auto untimed = !gate.direction || (gate.direction & 0x8000u) ?
                                     static_cast<u16>(position.x - gate.anchor.x) : position.x;
                complete_course_lap(car, alone, untimed);
            }
            checkpoint = step.checkpoint;
            runtime_.write16(car + 0xae, checkpoint);
        }
        const auto previous = xtr_previous_checkpoint(checkpoint, count);
        if (xtr_passes_checkpoint(read_course_checkpoint(gates, previous), position, true)) {
            if (trace_standings_) ++backward_gates_;
            checkpoint = previous;
            runtime_.write16(car + 0xae, checkpoint);
            if (static_cast<u16>(checkpoint + 1u) == count) {
                runtime_.write16(car + 0xb0, 0xffff);
                reversing = true;
            }
        }
        const auto progress = xtr_car_progress(read_course_checkpoint(gates, checkpoint).reference, position,
                                              checkpoint, count, runtime_.read16(car + 0xa2),
                                              runtime_.read16(car + 0xaa), runtime_.read16(car + 0xb2) != 0,
                                              reversing);
        runtime_.write32(0x8e1f1a + u32(id) * 4u, progress.distance);
        write_car_progress(car, id, progress.word);
    }

    void update_race_progress() {
        constexpr u32 car_base = 0x8e16da, car_stride = 0xe2, interval_address = 0x8e1536;
        const bool arena = (runtime_.read16(0x8e1540) & 0x8000u) != 0;
        const auto cars = runtime_.read16(0x8e1422);
        if (arena) {
            switch (xtr_update_arena_progress(race_effect_memory())) {
            case XTR_ARENA_PROGRESS_PUBLISH:
                return_from_standings(false);
                return;
            case XTR_ARENA_PROGRESS_LOCKED: case XTR_ARENA_PROGRESS_WAIT:
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
                return;
            case XTR_ARENA_PROGRESS_INVALID:
                throw FatalError{"invalid XTR arena standings", car_base};
            }
        }
        const auto interval = static_cast<u16>(runtime_.read16(interval_address) - 1u);
        runtime_.write16(interval_address, interval);
        const auto count = runtime_.read16(0x8e1f9e);
        bool due = (interval & 0x8000u) != 0;
        if (!due) {
            const auto final_gate = static_cast<u16>(count - 1u);
            for (u32 i = 0; i < cars; ++i)
                if (runtime_.read16(car_base + i * car_stride + 0xae) == final_gate) {
                    due = true;
                    break;
                }
        }
        if (!due) {
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return;
        }
        runtime_.write16(interval_address, 3);
        const auto gates = runtime_.read32(0x8e1fb6);
        for (u16 i = 0; i < cars; ++i)
            update_course_progress(car_base + u32(i) * car_stride, static_cast<u16>(i + 1u), gates, count, cars == 1);
        return_from_standings(true);
    }

    void copy_race_result_notices(u32 source, u32 destination) {
        for (u32 offset = 0; offset < 32; offset += 4)
            runtime_.write32(destination + offset, runtime_.read32(source + offset));
    }

    void show_race_result_notices(u32 notices, bool clear) {
        with_race_notice_registers([&] {
            for (unsigned slot = 0; slot < 4; ++slot) {
                for (unsigned reg = 4; reg <= 7; ++reg, notices += 2)
                    cpu_.d[reg] = sign_extend_16(runtime_.read16(notices));
                call(clear ? 0x91cad0 : 0x91ca64);
            }
        });
    }

    void tick_race_results() {
        constexpr u32 state = 0x90fa10, delay = 0x90fa0e, start = 0x90fa12;
        constexpr u32 active = 0x90f9a8, primary = 0x90f9c8, alternate = 0x90f9e8;
        const auto field = runtime_.read32(0x8e14b6);
        const auto step = xtr_results_tick(runtime_.read16(state), runtime_.read16(delay),
                                           field, runtime_.read32(start));
        switch (step.action) {
        case XTR_RESULTS_UNCHANGED:
            break;
        case XTR_RESULTS_WAIT:
            runtime_.write16(delay, step.countdown);
            break;
        case XTR_RESULTS_BEGIN:
            if (trace_standings_) ++result_rollouts_;
            runtime_.write16(delay, step.countdown);
            runtime_.write16(state, 0xffff);
            runtime_.write32(0x912ce4, 0x10101010);
            runtime_.write32(0x912cfc, 0x10101010);
            runtime_.write32(start, field);
            copy_race_result_notices(active, primary);
            break;
        case XTR_RESULTS_PRIMARY:
            if (trace_standings_) ++primary_results_;
            show_race_result_notices(active, true);
            copy_race_result_notices(primary, active);
            show_race_result_notices(active, false);
            break;
        case XTR_RESULTS_ALTERNATE:
            if (trace_standings_) ++alternate_results_;
            copy_race_result_notices(alternate, active);
            show_race_result_notices(active, false);
            break;
        }
    }

    void load_cup_opponent_presets() {
        const auto cup = static_cast<u16>(cpu_.d[0]), round = static_cast<u16>(cpu_.d[1]);
        const auto preset = static_cast<u16>(cpu_.d[2]);
        for (u32 slot = 0; slot < 8; ++slot) {
            const auto roster = 0x882d6c + slot * 0x22u;
            if (runtime_.read16(roster)) continue;
            const auto seat = runtime_.read16(roster + 2);
            const auto variant = runtime_.read8(0x87e614 + xtr_cup_variant_offset(cup, round, preset, seat));
            const auto copy = xtr_cup_driver_copy(seat, variant);
            for (u32 offset = 0; offset < 44; ++offset)
                runtime_.write8(0x883c3c + copy.target_offset + offset,
                                  runtime_.read8(0x882e7c + copy.source_offset + offset));
            if (trace_standings_) ++cup_presets_;
        }
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void reverse_cup_grid() {
        constexpr u32 grid = 0x883d9c;
        const auto count = u32(static_cast<u16>(cpu_.d[0])) + static_cast<u16>(cpu_.d[1]) +
                           static_cast<u16>(cpu_.d[2]);
        std::vector<u16> order(count);
        for (u32 i = 0; i < count; ++i)
            order[i] = runtime_.read16(grid + i * 2u);
        xtr_reverse_grid(order.data(), order.size());
        for (u32 i = 0; i < count; ++i)
            runtime_.write16(grid + i * 2u, order[i]);
        if (trace_standings_) ++cup_grid_reversals_;
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void order_cup_points() {
        std::array<XtrCupPlace, 8> order;
        for (u32 i = 0; i < order.size(); ++i) {
            const auto driver = 0x882d6c + i * 0x22u;
            order[i] = {driver, runtime_.read16(driver + 6)};
        }
        xtr_sort_cup_points(order.data(), order.size());
        for (u32 i = 0; i < order.size(); ++i)
            runtime_.write32(0x878314 + i * 4u, order[i].driver);
        if (trace_standings_) ++cup_podium_orders_;
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    static constexpr u32 menu_preferences = 0x8785f2, menu_roster = 0x882d6c, menu_grid = 0x883d9c;
    static constexpr u32 cup_rounds_left = 0x87854c, cup_next_course = 0x878556, cup_round = 0x87855a;
    static constexpr u32 cup_opening_grid = 0x878565, menu_cancelled = 0x87856a;
    static constexpr u32 menu_display_buffer = 0x876408, menu_display_bytes = 320u * 256u;

    static constexpr u32 menu_driver(u16 seat) {
        return menu_roster + u32(seat) * 0x22u;
    }

    XtrCupScore cup_driver(u32 driver) {
        return {runtime_.read16(driver) != 0, runtime_.read16(driver + 4) != 0,
                runtime_.read8(driver + 0x19) != 0,
                runtime_.read16(driver + 6), runtime_.read32(driver + 8)};
    }

    void init_cup_cursor() {
        cpu_.d[0] = xtr_cup_record_offset(runtime_.read16(menu_preferences + 0x64));
        cpu_.a[0] = 0x87e614u + static_cast<std::int16_t>(cpu_.d[0]);
        cpu_.a[1] = cpu_.a[0] + 0x22;
        runtime_.write16(0x87854a, 0); // No enclosing championship.
        runtime_.write16(cup_rounds_left, runtime_.read16(cpu_.a[0] + 0x20));
        runtime_.write32(0x878552, cpu_.a[1]);
        runtime_.write32(cup_next_course, cpu_.a[1]);
        sem::logic_flags32(cpu_, cpu_.a[1]);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void menu_call_then(u32 target, u32 resume) {
        // The preview, Race, result and award screens can all span many
        // SDL fields. Leave their continuations on the existing menu stack.
        runtime_.push32(cpu_, resume);
        cpu_.pc = target;
    }

    void tune_season_grid() {
        xtr_season_tune_opponents(menu_memory(), runtime_.read16(XTR_SEASON_SETTINGS + 0x62),
                                 runtime_.read16(XTR_SEASON_LEG), runtime_.read16(XTR_SEASON_ROUND));
    }

    void consume_season_round(bool bonus, bool skipped) {
        const auto next = xtr_consume_season_round(menu_memory(), bonus, skipped);
        if (next.progress == XTR_SEASON_END) {
            if (bonus) cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            else {
                runtime_.write8(XTR_SEASON_FINAL_STANDINGS, 0xff);
                menu_call_then(0x8729b2, 0x873e2c);
            }
            return;
        }
        const bool next_cup = next.progress == XTR_SEASON_NEXT_CUP;
        if (next.garage) {
            // Address the original continuation for this type of transition
            // so that the counters do not move while players are in the garage.
            menu_call_then(0x87156a, next_cup ? 0x873dde : 0x873dba);
        } else {
            xtr_advance_season(menu_memory(), next.progress);
            cpu_.pc = bonus ? 0x873ea2 : 0x873d38;
        }
    }

    void step_season() {
        const auto cancelled = [&] { return runtime_.read8(XTR_PREVIEW_CANCELLED) != 0; };
        const auto leave = [&] { cpu_.pc = pop_ram32_68020(runtime_, cpu_); };
        const auto after_preview = [&](bool bonus) {
            if (cancelled()) {
                leave();
            } else if (!bonus && !runtime_.read8(XTR_SEASON_OPENING_RACE)) {
                for (unsigned i = 0; i < 3; ++i)
                    cpu_.d[i] = runtime_.read16(XTR_SEASON_SETTINGS + 0xa + 2 * i);
                menu_call_then(0x886402, 0x873d90);
            } else {
                menu_call_then(0x8740d6, bonus ? 0x873ede : 0x873d94);
            }
        };
        switch (cpu_.pc) {
        case 0x873d1c:
            xtr_begin_season(menu_memory(), false);
            [[fallthrough]];
        case 0x873d38:
            tune_season_grid();
            if (runtime_.read16(runtime_.read32(XTR_PREVIEW_COURSE) + 0x20) == 1)
                consume_season_round(false, true);
            else menu_call_then(0x870708, 0x873d66);
            return;
        case 0x873d66: after_preview(false); return;
        case 0x873d90: menu_call_then(0x8740d6, 0x873d94); return;
        case 0x873d94:
            runtime_.write8(XTR_SEASON_OPENING_RACE, 0);
            if (cancelled()) leave();
            else menu_call_then(0x8729b2, 0x873da8);
            return;
        case 0x873da8: consume_season_round(false, false); return;
        case 0x873dba: case 0x873dde:
            xtr_advance_season(menu_memory(), cpu_.pc == 0x873dde ? XTR_SEASON_NEXT_CUP : XTR_SEASON_NEXT_COURSE);
            cpu_.pc = 0x873d38;
            return;
        case 0x873e2c:
            if (!runtime_.read8(XTR_SEASON_SETTINGS + 0x68))
                call(0x87309a); // The original podium test reads the sorted roster.
            if (xtr_season_eligible_award(menu_memory())) menu_call_then(0x8734e0, 0x873e56);
            else leave();
            return;
        case 0x873e56:
            if (xtr_season_eligible_bonus(menu_memory())) menu_call_then(0x873c68, 0x873e84);
            else leave();
            return;
        case 0x873e84: menu_call_then(0x87156a, 0x873e88); return;
        case 0x873e88: menu_call_then(0x873e8e, 0x873e8c); return;
        case 0x873e8c: leave(); return;
        case 0x873e8e:
            xtr_begin_season(menu_memory(), true);
            [[fallthrough]];
        case 0x873ea2:
            tune_season_grid();
            if (runtime_.read16(runtime_.read32(XTR_PREVIEW_COURSE) + 0x20) != 1)
                consume_season_round(true, true);
            else menu_call_then(0x870708, 0x873ed0);
            return;
        case 0x873ed0: after_preview(true); return;
        case 0x873ede:
            if (cancelled()) leave();
            else menu_call_then(0x8729b2, 0x873eea);
            return;
        case 0x873eea: consume_season_round(true, false); return;
        }
    }

    void redraw_season_garage() {
        xtr_draw_garage_details(menu_memory(), paint_preview_line, this);
    }

    void select_garage_menu() {
        art_.season_driver(runtime_.read16(runtime_.read32(XTR_GARAGE_DRIVER) + 2));
        cpu_.a[0] = XTR_GARAGE_MENU;
        call(xtr::menu_open_entry);
        redraw_season_garage();
    }

    void open_season_garage() {
        art_.background(xtr::FrontendArt::Scene::Menu);
        call(0x86c674);
        xtr_open_season_garage(menu_memory());
        select_garage_menu();
        xtr_publish_season_garage(menu_memory());
    }

    void close_season_garage() {
        xtr_preview_leave(menu_memory());
        call(0x86c674);
    }

    void tick_season_garage() {
        const auto action = xtr_poll_season_garage(menu_memory());
        if (action == XTR_GARAGE_LEAVE) {
            close_season_garage();
            return;
        }
        constexpr std::array<u32, 4> targets{0, 0x86e590, xtr::menu_up_entry, xtr::menu_down_entry};
        if (const auto target = targets[action]) {
            call(target);
            xtr_menu_start_input_cooldown(menu_memory());
            sem::logic_flags16(cpu_, 10);
        }
    }

    void call_racing_service(u32 offset) {
        cpu_.a[6] = runtime_.read32(0x8785d0);
        call(cpu_.a[6] - offset);
    }

    void call_menu_allocator(u32 offset) {
        cpu_.a[6] = runtime_.read32(4);
        call(cpu_.a[6] - offset);
    }

    void clear_race_frontend_keys() {
        for (u32 address = 0x876272; address <= 0x876276; address += 2)
            runtime_.write16(address, 0);
        sem::logic_flags16(cpu_, 0);
    }

    static bool menu_race_service(void* context, XtrMenuRaceOperation op) {
        return static_cast<Frontend*>(context)->apply_menu_race_service(op);
    }

    static constexpr u32 race_module_pointer = 0x8767fc, race_module_length = 0x876800;
    static constexpr u32 module_catalogue = 0x883dec, module_record_bytes = 0x22;
    static constexpr u32 module_count = 0x87c8b0, module_choice = menu_preferences + 0x12;

    void release_race_module_asset() {
        const auto address = cpu_.d[0] = runtime_.read32(race_module_pointer);
        sem::logic_flags32(cpu_, address);
        if (!address) return;
        services_->release_race_block(cpu_, address, runtime_.read32(race_module_length));
        runtime_.write32(race_module_pointer, 0);
        runtime_.write32(race_module_length, 0);
        sem::logic_flags32(cpu_, 0);
    }

    void load_race_module() {
        constexpr u32 last_module = 0x86cf82;
        cpu_.a[0] = menu_preferences;
        const auto flags = runtime_.read8(menu_preferences + 0x10);
        const auto previous = runtime_.read16(last_module);
        const auto count = runtime_.read16(module_count);
        auto choice = runtime_.read16(module_choice);
        cpu_.z = !(flags & XTR_TRACKER_ENABLED);
        if (cpu_.z) {
            runtime_.write32(menu_preferences + 0x14, 0);
            call(0x86c65a);
            release_race_module_asset();
            call(0x86c674);
            return;
        }
        if (static_cast<std::int16_t>(choice) < 0) {
            // Select a real module, avoiding an immediate repeat when a choice exists.
            if (count <= 2) choice = count ? count - 1 : 0;
            else {
                do {
                    cpu_.d[0] = count - 1;
                    call(0x87bfaa);
                    choice = static_cast<u16>(cpu_.d[0] + 1);
                } while (choice == previous);
            }
        }
        cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | choice;
        sem::cmp16(cpu_, choice, previous);
        if (!choice || choice >= count) {
            runtime_.write32(menu_preferences + 0x14, 0);
            return;
        }
        if (choice == previous && runtime_.read32(race_module_pointer)) {
            runtime_.write32(menu_preferences + 0x14, runtime_.read32(race_module_pointer));
            return;
        }
        runtime_.write16(last_module, choice);
        call(0x86c65a);
        release_race_module_asset();
        const auto record = module_catalogue + choice * module_record_bytes;
        const auto* raw = track_memory(record, 32);
        const auto* end = std::find(raw, raw + 32, 0);
        const std::string name(reinterpret_cast<const char*>(raw), end - raw);
        const auto bytes = services_->read_data_asset("Modules/" + name, 0x86ce24);
        const auto length = static_cast<u32>(bytes.size());
        const auto address = services_->allocate_track_chunk(length, xtr::FrontendServices::TrackPool::samples);
        if (!address || !ram_.load(address, bytes.data(), length))
            throw FatalError{"could not stage the XTR race music module", record};
        runtime_.write32(race_module_pointer, address);
        runtime_.write32(race_module_length, length);
        runtime_.write8(menu_preferences + 0x11, runtime_.read8(record + 32));
        call(0x86c674);
        cpu_.a[0] = menu_preferences;
        runtime_.write32(menu_preferences + 0x14, address);
        sem::logic_flags32(cpu_, address);
    }

    bool apply_menu_race_service(XtrMenuRaceOperation op) {
        switch (op) {
        case XTR_MENU_REGISTER_COURSE: {
            cpu_.a[0] = menu_preferences;
            cpu_.a[1] = 0x86d3f8; // Existing course allocator callbacks.
            cpu_.a[2] = 0x86d4f6;
            runtime_.write16(menu_preferences + 0x60, 0);
            call_racing_service(0x42);
            cpu_.a[6] = 0xdff000;
            cpu_.a[0] = menu_preferences;
            const auto course = runtime_.read32(menu_preferences + 0x38);
            sem::logic_flags32(cpu_, course);
            return course != 0;
        }
        case XTR_MENU_LOAD_RACE_MODULE:
            load_race_module();
            break;
        case XTR_MENU_RELEASE_DISPLAY:
            call(0x86c65a);
            cpu_.d[0] = menu_display_bytes;
            cpu_.a[1] = runtime_.read32(menu_display_buffer);
            call_menu_allocator(0xd2);
            break;
        case XTR_MENU_MARK_RACE_PENDING:
            cpu_.a[0] = menu_preferences;
            runtime_.write16(menu_preferences + 0x60, 3);
            sem::logic_flags16(cpu_, 3);
            break;
        case XTR_MENU_RESET_RACE_INPUT:
            sem::logic_flags8(cpu_, 0); // No removable-media transaction in the bundled build.
            cpu_.a[6] = 0xdff000;
            clear_race_frontend_keys();
            break;
        case XTR_MENU_RELEASE_COURSE: {
            cpu_.a[0] = menu_preferences;
            const auto course = runtime_.read32(menu_preferences + 0x38);
            sem::logic_flags32(cpu_, course);
            if (course) {
                cpu_.a[0] = course;
                call_racing_service(0x24);
            }
            break;
        }
        case XTR_MENU_ALLOCATE_DISPLAY:
            cpu_.d[0] = menu_display_bytes;
            cpu_.d[1] = 0x10002; // Original cleared menu arena allocation.
            call_menu_allocator(0xc6);
            runtime_.write32(menu_display_buffer, cpu_.d[0]);
            sem::logic_flags32(cpu_, cpu_.d[0]);
            return cpu_.d[0] != 0;
        case XTR_MENU_RESTORE_DISPLAY:
            call(0x86c674);
            break;
        case XTR_MENU_RACE_REPORTED_ERROR: {
            cpu_.a[0] = menu_preferences;
            const auto status = runtime_.read16(menu_preferences + 0x60);
            sem::logic_flags16(cpu_, status);
            return status != 0;
        }
        case XTR_MENU_NOTIFY_LINK_ERROR:
            if (runtime_.read8(menu_preferences + 0x4a))
                call(0x876142); // Original notification on the link-only error route.
            break;
        }
        return true;
    }

    void start_prepared_menu_race() {
        cpu_.d[0] = u32(runtime_.read16(0x876a7e)) * 0x20u;
        cpu_.a[0] = 0x88400cu + static_cast<std::int16_t>(cpu_.d[0]);
        call_racing_service(0x5a);
        cpu_.d[1] = 0x87856c;
        cpu_.d[2] = cpu_.d[3] = 0;
        sem::logic_flags32(cpu_, 0);
        menu_call_then(0x9fb2dc, 0x874190); // RunSeg consumes the displaced sound-release call.
    }

    void show_race_launch_error() {
        // The original uses the stock menu background and two text rows.
        // The beam waits and copper installs are unnecessary in the SDL view.
        runtime_.write32(0x876418, 0xa918);
        call(0x86c65a);
        cpu_.a[0] = runtime_.read32(0x8765da);
        cpu_.a[1] = runtime_.read32(menu_display_buffer);
        call_racing_service(0x4e);
        call(0x86c674);
        call(0x87b6e2);
        runtime_.write32(0x876418, 0xcd74);
        for (const auto& row : std::array<std::array<u32, 3>, 2>{{{0x878588, 12, 2}, {0x8785a2, 14, 4}}}) {
            cpu_.a[0] = row[0];
            call(0x87b546);
            cpu_.d[1] = row[1];
            cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | row[2];
            call(0x87b570);
        }
        runtime_.write8(0x877a52, 0xff);
        runtime_.write8(0x877a51, 0);
        cpu_.pc = 0x8742b2;
    }

    void restore_menu_after_race() {
        switch (xtr_menu_restore_after_race(menu_race_service, this)) {
        case XTR_MENU_RACE_RETURNED:
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            break;
        case XTR_MENU_RACE_ERROR_NOTICE:
            menu_call_then(0x874208, 0x874206);
            break;
        case XTR_MENU_RACE_NO_DISPLAY:
            cpu_.pc = 0x86c64c; // Original out-of-memory exit.
            break;
        }
    }

    XtrCourseName read_course_name(u32 entry) {
        XtrCourseName name{};
        for (u32 i = 0; i < XTR_COURSE_NAME_BYTES; ++i)
            if (!(name.title[i] = static_cast<char>(runtime_.read8(entry + i)))) break;
        return name;
    }

    void set_single_opponents() {
        constexpr u32 schedule_base = 0x87e614, standalone_courses = 0x88096c;
        const auto selected = static_cast<u16>(cpu_.d[0]);
        const auto preset = static_cast<u16>(cpu_.d[1]);
        const auto linked = static_cast<u8>(cpu_.d[2]) != 0;
        std::array<XtrCupSchedule, XTR_SCHEDULE_CUPS> cups{};
        XtrCourseName name{};
        if (!linked) {
            name = read_course_name(standalone_courses + u32(selected) * 0x24u);
            for (u16 cup = 0; cup < cups.size(); ++cup) {
                const auto entry = schedule_base + xtr_cup_record_offset(cup);
                cups[cup].count = runtime_.read16(entry + 0x20);
                if (cups[cup].count > XTR_CUP_MAX_ROUNDS)
                    throw FatalError{"invalid XTR Cup round count", entry};
                for (unsigned round = 0; round < cups[cup].count; ++round)
                    cups[cup].course[round] = read_course_name(entry + 0x22 + round * 0x24u);
            }
        }
        const auto pick = xtr_single_opponent_set(&name, cups.data(), linked);
        for (unsigned i = 0; i < XTR_CUP_FIELD_SIZE; ++i) {
            const auto driver = menu_driver(i);
            if (runtime_.read16(driver)) continue;
            const auto seat = runtime_.read16(driver + 2);
            const auto source = pick.from_cup
                ? schedule_base + xtr_cup_variant_offset(pick.cup, pick.round, preset, seat)
                : 0x8844de + xtr_single_default_variant_offset(preset, seat);
            const auto copy = xtr_cup_driver_copy(seat, runtime_.read8(source));
            for (u32 byte = 0; byte < 44; ++byte)
                runtime_.write8(0x883c3c + copy.target_offset + byte,
                                runtime_.read8(0x882e7c + copy.source_offset + byte));
        }
        cpu_.d[0] = XTR_CUP_FIELD_SIZE;
        cpu_.d[1] = XTR_CUP_FIELD_SIZE;
        sem::cmp32(cpu_, XTR_CUP_FIELD_SIZE, XTR_CUP_FIELD_SIZE);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void start_single_race() {
        cpu_.a[0] = menu_preferences;
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | runtime_.read16(cup_round);
        cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | runtime_.read16(menu_preferences + 2);
        cpu_.d[2] = (cpu_.d[2] & 0xffffff00u) | runtime_.read8(menu_preferences + 0x4a);
        call(0x885f62);
        menu_call_then(0x8740d6, 0x873f70);
    }

    void prepare_cup_round() {
        cpu_.a[0] = menu_preferences;
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | runtime_.read16(menu_preferences + 0x64);
        cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | runtime_.read16(cup_round);
        cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | runtime_.read16(menu_preferences + 2);
        menu_call_then(0x8861f8, 0x873a50);
    }

    void show_cup_preview() {
        menu_call_then(0x870708, 0x873a9c);
    }

    void show_cup_elimination(u32 resume) {
        // Original Game Over entry after its obsolete beam wait.
        menu_call_then(0x873b4c, resume);
    }

    void start_cup_race() {
        menu_call_then(0x8740d6, 0x873ad6);
    }

    void set_cup_grid() {
        if (runtime_.read8(cup_opening_grid)) {
            start_cup_race();
            return;
        }
        const auto preferences = cpu_.a[0]; // Kept by the original seed routine.
        for (unsigned i = 0; i < 3; ++i)
            cpu_.d[i] = (cpu_.d[i] & 0xffff0000u) | runtime_.read16(preferences + 0xa + i * 2);
        menu_call_then(0x886402, 0x873ad2);
    }

    void advance_cup_cursor() {
        XtrCupCursor cursor{runtime_.read32(cup_next_course), runtime_.read16(cup_rounds_left),
                            runtime_.read16(cup_round)};
        const bool another = xtr_cup_advance(&cursor);
        runtime_.write16(cup_rounds_left, cursor.remaining);
        if (!another) {
            menu_call_then(0x8734e0, 0x873b4a);
            return;
        }
        runtime_.write32(cup_next_course, cursor.course);
        runtime_.write16(cup_round, cursor.round);
        prepare_cup_round();
    }

    void choose_cup_intro() {
        cpu_.a[0] = runtime_.read32(cup_next_course);
        const auto kind = runtime_.read16(cpu_.a[0] + 0x20);
        const auto preset = runtime_.read16(menu_preferences + 2);
        const bool unrestricted = runtime_.read8(menu_preferences + 0x68) != 0;
        std::array<XtrCupScore, XTR_CUP_FIELD_SIZE> roster{};
        if (kind == 1 && preset && !unrestricted)
            for (unsigned i = 0; i < roster.size(); ++i)
                roster[i] = cup_driver(menu_driver(i));
        switch (xtr_cup_intro(kind, preset, unrestricted, roster.data())) {
        case XTR_CUP_PREVIEW: show_cup_preview(); break;
        case XTR_CUP_BONUS_INTRO: menu_call_then(0x873c68, 0x873a98); break;
        case XTR_CUP_SKIP_COURSE: advance_cup_cursor(); break;
        }
    }

    void finish_cup_round() {
        cpu_.a[0] = menu_preferences;
        const bool unrestricted = runtime_.read8(menu_preferences + 0x68) != 0;
        const auto kind = runtime_.read16(runtime_.read32(cup_next_course) + 0x20);
        std::array<bool, XTR_CUP_QUALIFYING_PLACES> human{};
        if (!unrestricted && kind != 1)
            for (unsigned i = 0; i < human.size(); ++i)
                human[i] = runtime_.read16(menu_driver(runtime_.read16(menu_grid + i * 2u))) != 0;
        if (xtr_cup_qualified(kind, unrestricted, human.data()))
            advance_cup_cursor();
        else
            show_cup_elimination(0x873b28);
    }

    void score_frontend_results() {
        constexpr u32 score_table = 0x878334, adjustment_table = 0x878344;
        for (unsigned i = 0; i < XTR_CUP_FIELD_SIZE; ++i) {
            const auto seat = runtime_.read16(menu_grid + i * 2u);
            const auto driver = menu_driver(seat);
            auto score = cup_driver(driver);
            const auto points = runtime_.read16(score_table + i * 2u);
            const auto adjustment = runtime_.read32(adjustment_table + i * 4u);
            if (xtr_cup_score(&score, i, points, adjustment)) {
                runtime_.write16(driver + 6, score.points);
                runtime_.write32(driver + 8, score.rank_adjustment);
                cpu_.d[0] = adjustment;
            } else {
                cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | seat;
            }
            if (i) runtime_.write8(driver + 0x19, 0xff);
            cpu_.a[2] = driver;
            cpu_.d[1] = u32(seat) * 0x22u;
        }
        cpu_.a[0] = menu_grid + XTR_CUP_FIELD_SIZE * 2u;
        cpu_.a[1] = menu_roster;
        cpu_.a[3] = score_table;
        cpu_.a[4] = adjustment_table;
        cpu_.d[5] = 1;
        cpu_.d[6] = XTR_CUP_FIELD_SIZE;
        cpu_.d[7] = 0xffff;
        sem::logic_flags32(cpu_, 1);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void show_post_race(XtrPostRacePage page) {
        runtime_.write32(0x876418, 0xdf60);
        art_.clear_text();
        post_race_page_ = page;
        if (page == XTR_POST_STANDINGS) {
            call(0x87309a);
            if (!xtr_draw_season_standings(menu_memory(), paint_preview_line, this))
                throw FatalError{"invalid XTR standings roster", XTR_SEASON_ROSTER};
        } else if (!xtr_draw_post_race(menu_memory(), page, paint_preview_line, this)) {
            throw FatalError{"invalid XTR results roster or race mode", menu_preferences};
        }
        xtr_begin_results_confirm(menu_memory());
        cpu_.pc = 0x8730ea;
    }

    void draw_record_letter(unsigned col, u8 letter) {
        if (!art_.glyph(letter == '[' ? '<' : letter, col, 16, 4))
            throw FatalError{"unsupported native XTR initials glyph", cpu_.pc};
    }

    void open_post_race() {
        call(0x86c65a);
        art_.background(xtr::FrontendArt::Scene::Menu);
        call(0x86c674);
        art_.sponsor();
        call(0x873042);
        const auto memory = menu_memory();
        const auto page = xtr_post_race_page(memory);
        if (xtr_post_race_may_set_record(memory) && xtr_begin_initials(memory, &initials_)) {
            call(0x86c674);
            art_.lap_record();
            art_.clear_text();
            runtime_.write32(0x876418, 0xdf60);
            print_preview_line({0x8784ca, 0, 12, 0, true});
            draw_record_letter(14, initials_.letter);
            cpu_.pc = 0x873284;
        } else {
            show_post_race(page);
        }
    }

    void poll_record_initials() {
        switch (xtr_initials_tick(menu_memory(), &initials_)) {
        case XTR_INITIALS_WAITING: return;
        case XTR_INITIALS_ERASED: draw_record_letter(15 + initials_.entered, ' '); break;
        case XTR_INITIALS_LETTER: case XTR_INITIALS_ACCEPTED: break;
        case XTR_INITIALS_DONE:
            call(0x86c65a);
            art_.background(xtr::FrontendArt::Scene::Menu);
            call(0x86c674);
            art_.sponsor();
            services_->save_lap_times();
            show_post_race(xtr_post_race_page(menu_memory()));
            return;
        }
        draw_record_letter(14 + initials_.entered, initials_.letter);
    }

    void poll_post_race() {
        if (!xtr_results_confirmed(menu_memory())) return;
        if (post_race_page_ == XTR_POST_SEASON_RANKS) {
            show_post_race(XTR_POST_STANDINGS);
        } else {
            runtime_.write32(0x876418, 0xa918);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
        }
    }

    void open_finish_screen(XtrFinishScreen screen) {
        if (screen != XTR_FINISH_AWARD) runtime_.write32(0x876418, 0xa918);
        call(0x86c65a);
        switch (screen) {
        case XTR_FINISH_AWARD: art_.cup_award(); break;
        case XTR_FINISH_UNQUALIFIED:
            art_.background(xtr::FrontendArt::Scene::Menu);
            art_.game_over();
            break;
        case XTR_FINISH_BONUS: art_.bonus(); break;
        }
        call(0x86c674);
        if (screen == XTR_FINISH_AWARD) call(0x87309a);
        const auto presentation = xtr_begin_finish_screen(menu_memory(), screen);
        if (screen == XTR_FINISH_AWARD) art_.award_place(presentation.place);
        if (presentation.has_caption) print_preview_line(presentation.caption);
        cpu_.pc = screen == XTR_FINISH_AWARD ? 0x8736e2 : screen == XTR_FINISH_BONUS ? 0x873ce0 : 0x873c08;
    }

    void poll_finish_screen(XtrFinishScreen screen) {
        if (!xtr_finish_screen_confirmed(menu_memory(), screen)) return;
        xtr_close_finish_screen(menu_memory(), screen);
        call(0x86c65a);
        call(0x86c674);
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void export_race_results() {
        constexpr u32 car_base = 0x8e16da, car_stride = 0xe2, roster_stride = 0x22;
        const auto settings = runtime_.read32(0x8e1f60);
        runtime_.write8(settings + 0x42, 0xff);
        const auto return_snapshot = runtime_.read32(settings + 0x44);
        for (u32 offset = 0; offset < 0x38a; offset += 2)
            runtime_.write16(return_snapshot + offset, runtime_.read16(0x8df6e8 + offset));

        const auto roster = runtime_.read32(settings + 0x50);
        const auto grid = runtime_.read32(settings + 0x58);
        const auto count = runtime_.read16(0x8e1422);
        for (u32 i = 0; i < count; ++i) {
            const auto car = car_base + i * car_stride;
            const auto driver = roster + i * roster_stride;
            const XtrCarResult round{
                runtime_.read32(car + 0xa6), runtime_.read32(car + 0xd0), runtime_.read32(car + 0xd4),
                runtime_.read16(car + 0x9c), runtime_.read16(car + 0xb2) != 0,
            };
            const auto merged = xtr_export_driver_result(runtime_.read32(driver + 8),
                                                           runtime_.read16(driver + 4), round);
            runtime_.write32(driver + 8, merged.total);
            runtime_.write16(driver + 0xc, merged.lap_record);
            runtime_.write32(driver + 0x1a, merged.stat_a);
            runtime_.write32(driver + 0x1e, merged.stat_b);
            if (round.finished) runtime_.write16(driver + 4, merged.unfinished);
            const auto rank_index = static_cast<u16>(runtime_.read16(car + 0xaa) - 1u);
            runtime_.write16(grid + sign_extend_16(rank_index) * 2u, static_cast<u16>(i));
        }
        if (runtime_.read16(0x8e1420)) {
            constexpr u32 ordered_grid = 0x8e1eda, unfinished_grid = 0x8e1eea;
            std::vector<XtrResultGridSlot> slots(count);
            for (u32 i = 0; i < count; ++i) {
                const auto driver = runtime_.read16(grid + i * 2u);
                const auto car = car_base + sign_extend_16(static_cast<u16>(driver * car_stride));
                slots[i] = {driver, runtime_.read16(car + 2) != 0 && runtime_.read16(car + 0xb2) == 0};
            }
            std::vector<u16> order(count), delayed(count);
            const auto unfinished = xtr_finishers_first(slots.data(), slots.size(), order.data(), delayed.data());
            for (u32 i = 0; i < unfinished; ++i)
                runtime_.write16(unfinished_grid + i * 2u, delayed[i]);
            for (u32 i = 0; i < count; ++i)
                runtime_.write16(ordered_grid + i * 2u, order[i]);
            if (unfinished) {
                for (u32 i = 0; i < 8; ++i)
                    runtime_.write16(grid + i * 2u, runtime_.read16(ordered_grid + i * 2u));
                if (trace_standings_) deferred_drivers_ += static_cast<unsigned>(unfinished);
            }
        }
        if (trace_standings_) ++race_exports_;
        cpu_.pc = pop_ram32_68020(runtime_, cpu_);
    }

    void turn_car(bool left) {
        const auto car = cpu_.a[4];
        XtrTurn turn{runtime_.read16(car + 0x52), runtime_.read16(car + 0x64),
                     runtime_.read16(car + 0x4c), runtime_.read16(car + 0x4e),
                     runtime_.read16(car + 2) != 0};
        const auto boundary = xtr_apply_turn(&turn, left, cpu_.x);
        runtime_.write16(car + 0x52, turn.rate);
        runtime_.write16(0x8e150e, boundary.reversing ? 0xffff : 0);
        if (boundary.steering)
            runtime_.write16(0x8e1508, 1);
        auto word = [&](unsigned reg, u16 value) { cpu_.d[reg] = (cpu_.d[reg] & 0xffff0000u) | value; };
        if (boundary.load_d0) word(0, boundary.d0);
        if (boundary.load_d1) word(1, boundary.d1);
        if (boundary.load_d2_d4) {
            word(2, boundary.d2);
            word(4, boundary.d4);
        }
        // This continuation immediately loads the effect word into D3,
        // replacing N/Z/V/C before any branch while retaining X.
        cpu_.x = boundary.extend;
        cpu_.pc = 0x915646;
    }

    void tick_throttle(bool accelerate, u32 next) {
        const auto car = cpu_.a[4];
        const auto shift = runtime_.read16(0x8e1408);
        XtrThrottle throttle{runtime_.read16(car + 0x64), runtime_.read32(car + 0x3c),
                             runtime_.read32(0x8e14b6), runtime_.read16(car + 0x46),
                             shift, runtime_.read16(car + 2) != 0, runtime_.read16(car + 4) == 10};
        const auto old_reverse_after = throttle.reverse_after;
        if (!accelerate && throttle.speed == 0) cpu_.d[1] = old_reverse_after;
        const auto curve = xtr_throttle_curve_index(&throttle, accelerate);
        u16 step = 0;
        if (curve >= 0) {
            const auto bank = runtime_.read16(car + 0x40);
            cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | bank;
            cpu_.a[0] = runtime_.read32(0x900f34 + 4 * static_cast<std::int16_t>(bank));
            step = runtime_.read16(cpu_.a[0] + 2 * curve);
            runtime_.write16(0x8e150c, 0);
        }
        const auto result = xtr_throttle_tick(&throttle, accelerate, next != 0x915646, step, cpu_.x);
        runtime_.write16(car + 0x64, throttle.speed);
        if (throttle.reverse_after != old_reverse_after)
            runtime_.write32(car + 0x3c, throttle.reverse_after);
        cpu_.d[0] = result.d0_is_deadline ? throttle.reverse_after :
            (cpu_.d[0] & 0xffff0000u) | result.d0;
        if (result.ai_derate) cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | shift;
        // Steering and effect dispatch both replace N/Z/V/C before use.
        cpu_.x = result.extend;
        cpu_.pc = next;
    }

    void integrate_steering() {
        const auto car = cpu_.a[4];
        XtrHeading heading{runtime_.read32(car + 0x5c), runtime_.read16(car + 0x64),
                           runtime_.read16(car + 0x52), runtime_.read16(car + 0x50),
                           runtime_.read16(0x8e1508) != 0};
        const auto before = heading.rate;
        const auto update = xtr_integrate_heading(&heading);
        if (before) {
            runtime_.write32(car + 0x5c, heading.heading);
            cpu_.d[5] = heading.heading;
            if (heading.steered) {
                runtime_.write16(car + 0x64, heading.speed);
                cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | update.drag;
            } else {
                runtime_.write16(car + 0x52, heading.rate);
            }
        }
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | static_cast<u16>(0u - update.rotation);
        cpu_.pc = xtr::car_motion_dispatch; // Shared with forced-motion item processing.
    }

    void follow_race_surface() {
        const auto car = cpu_.a[4];
        const auto offset = xtr_surface_tile_offset(cpu_.d[0], cpu_.d[1]);
        const auto material = runtime_.read8(runtime_.read32(0x8e1fae) + offset);
        const auto surface = 0x901bf8u + 8u * material;
        const bool coasting = runtime_.read16(0x8e150c) != 0;
        const auto speed = xtr_surface_speed(runtime_.read16(car + 0x64), runtime_.read16(surface + 2), coasting);
        if (speed.set_reverse_deadline)
            runtime_.write32(car + 0x3c, runtime_.read32(0x8e14b6) + 9u);
        const bool motion_hint = static_cast<std::int16_t>(speed.magnitude) > 640 &&
                                 (runtime_.read16(0x8e14c4) & 2u);
        runtime_.write16(car + 0x78, motion_hint ? 2 : 0);

        const XtrTravel body{runtime_.read32(car + 0x5c), runtime_.read32(car + 0x56),
                             static_cast<u16>(speed.scaled_speed), runtime_.read16(car + 0x3a),
                             runtime_.read16(car + 0x48), runtime_.read16(surface),
                             coasting, runtime_.read16(0x8e150e) != 0};
        const auto travel = xtr_surface_travel(&body);
        if (travel.heading_changed) {
            runtime_.write32(car + 0x56, travel.travel);
            cpu_.d[3] = travel.angle_step;
        }
        runtime_.write16(car + 0x5a, static_cast<u16>(travel.direction));
        runtime_.write16(car + 0x8a, static_cast<u16>((body.heading >> 8) & 0xffff) >> 2);
        runtime_.write16(car + 0x6a, travel.slip);

        // Continue into the surface effects with their speed,
        // material record, direction, and carry/extend state intact.
        cpu_.a[1] = surface;
        cpu_.d[2] = travel.heading_changed ? static_cast<u32>(travel.initial_left) : material;
        cpu_.d[4] = speed.scaled_speed;
        cpu_.d[5] = travel.direction;
        cpu_.d[6] = (travel.unrestricted_step & 0xffff0000u) | travel.slip;
        cpu_.d[7] = travel.speed_adjustment;
        sem::logic_flags16(cpu_, travel.slip);
        cpu_.x = travel.extend;
        cpu_.pc = 0x9168ea;
    }

    XtrRaceDirection race_direction(u32 table, u16 heading) {
        const auto index = 2 * static_cast<std::int16_t>(heading);
        return {runtime_.read16(table + index), runtime_.read16(table + 0x168 + index)};
    }

    void apply_ground_effect() {
        const auto car = cpu_.a[4];
        const auto surface = runtime_.read16(cpu_.a[1] + 4);
        const auto previous = runtime_.read16(car + 0x34);
        runtime_.write16(car + 0x36, previous);
        runtime_.write16(car + 0x34, surface);
        cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | surface;
        sem::logic_flags16(cpu_, surface);
        cpu_.pc = 0x916e5e;
        if (!surface) return;
        if (surface > 14) throw FatalError{"invalid XTR surface effect", 0x916b24};
        cpu_.a[2] = runtime_.read32(0x9170ba + 4u * surface);
        if (surface == 3) {
            collect_item_from_surface();
            return;
        }

        const XtrGroundCar before{previous, runtime_.read16(car + 4), static_cast<u16>(cpu_.d[4]),
                                  runtime_.read16(car + 0x66), runtime_.read16(car + 0x6a),
                                  runtime_.read16(car + 0x78), runtime_.read16(car + 6),
                                  runtime_.read16(car + 0x0e), runtime_.read16(car + 0x52),
                                  runtime_.read32(car + 8), runtime_.read32(car + 0x56),
                                  runtime_.read8(car + 0xb4), runtime_.read8(car + 0xb5)};
        auto after = before;
        const auto result = xtr_ground_effect(&after, surface, runtime_.read16(0x8e14c4));
        if (result == XTR_GROUND_UNLIFTED) throw FatalError{"unhandled XTR surface effect", 0x916b24};
        auto word = [&](u32 offset, u16 old_value, u16 value) {
            if (old_value != value) runtime_.write16(car + offset, value);
        };
        word(4, before.mode, after.mode);
        word(6, before.height, after.height);
        word(0x0e, before.animation_tag, after.animation_tag);
        word(0x66, before.residual, after.residual);
        word(0x6a, before.slip, after.slip);
        word(0x78, before.motion_hint, after.motion_hint);
        if (before.vertical_state != after.vertical_state)
            runtime_.write32(car + 8, after.vertical_state);
        if (before.travel != after.travel)
            runtime_.write32(car + 0x56, after.travel);
        if (before.cue != after.cue)
            runtime_.write8(car + 0xb4, after.cue);
        if (before.sound_stop != after.sound_stop)
            runtime_.write8(car + 0xb5, after.sound_stop);
        if (result == XTR_GROUND_STOPPED) {
            runtime_.write16(car + 0x64, 0);
            cpu_.d[4] = 0;
        } else {
            cpu_.d[4] = (cpu_.d[4] & 0xffff0000u) | after.speed;
        }
    }

    void collect_item_from_surface() {
        if (!xtr::collect_surface_pickup(cpu_, race_effect_memory()))
            throw FatalError{"invalid XTR pickup journal", 0x916c24};
    }

    void begin_wall_sweep() {
        const auto car = cpu_.a[4];
        const XtrRacePosition proposed{cpu_.d[0], cpu_.d[1]};
        const XtrRacePosition previous{runtime_.read32(car + 0x6c), runtime_.read32(car + 0x70)};
        const auto sweep = xtr_wall_sweep(runtime_.read32(0x8e1faa), proposed, previous);
        runtime_.push32(cpu_, proposed.z);
        runtime_.push32(cpu_, proposed.x);
        const auto word = [&](unsigned reg, u16 value) {
            cpu_.d[reg] = (cpu_.d[reg] & 0xffff0000u) | value;
        };
        word(2, sweep.proposed.x);
        word(3, sweep.proposed.z);
        word(4, sweep.previous.x);
        word(5, sweep.previous.z);
        cpu_.a[1] = 0x8e1524;
        cpu_.a[2] = sweep.first_cell;
        cpu_.a[3] = runtime_.read32(0x8e1fb2);
        for (unsigned i = 0; i < sweep.pending_words; ++i)
            runtime_.write32(cpu_.a[1] + 4 * i, sweep.pending[i]);
        cpu_.pc = 0x913b28;
    }

    void next_wall_record() {
        const auto id = runtime_.read8(cpu_.a[2]);
        ++cpu_.a[2];
        if (id == 0xff) {
            // End of this cell's indices. Zero ends the pending-cell list.
            cpu_.a[2] = runtime_.read32(cpu_.a[1]);
            cpu_.a[1] += 4;
            cpu_.pc = cpu_.a[2] ? 0x913b28 : 0x913cde;
            return;
        }
        cpu_.d[0] = id * 2u;
        cpu_.a[5] = cpu_.a[3] + id * 16u;
        sem::logic_flags16(cpu_, cpu_.d[0]);
        cpu_.x = 0;
        cpu_.pc = 0x913b3a;
    }

    void finish_wall_sweep() {
        cpu_.d[0] = runtime_.pop32(cpu_);
        cpu_.d[1] = runtime_.pop32(cpu_);
        cpu_.d[4] = (cpu_.d[4] & 0xffff0000u) | (runtime_.read16(cpu_.a[4] + 0x7c) >> 1);
        cpu_.a[1] = 0x8e16da;
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | sem::sub<16>(cpu_, runtime_.read16(0x8e1422), 1);
        cpu_.pc = 0x913cf6; // Resume at the first peer in the original car list.
    }

    void test_wall_contact() {
        const auto wall = cpu_.a[5];
        const XtrWall segment{{runtime_.read16(wall), runtime_.read16(wall + 2)},
                              {runtime_.read16(wall + 4), runtime_.read16(wall + 6)},
                              runtime_.read16(wall + 0x0a), runtime_.read16(wall + 0x0c)};
        const auto result = xtr_wall_contact({static_cast<u16>(cpu_.d[2]), static_cast<u16>(cpu_.d[3])},
                                             {static_cast<u16>(cpu_.d[4]), static_cast<u16>(cpu_.d[5])}, segment);
        if (!result.hit) {
            cpu_.pc = 0x913b28; // Advance the same wall list, including its terminator.
            return;
        }
        if (trace_contacts_ && !runtime_.read8(wall + 0x0e)) ++wall_contacts_;
        cpu_.d[0] = result.wall_fraction;
        cpu_.d[1] = result.denominator;
        cpu_.d[6] = result.wall_fraction_product;
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | result.x_from_wall;
        cpu_.x = result.extend;
        cpu_.pc = 0x913c26;
    }

    void respond_to_wall_contact() {
        const auto wall = cpu_.a[5];
        const auto car = cpu_.a[4];
        const auto first = runtime_.read8(wall + 0x0e);
        cpu_.d[0] = (cpu_.d[0] & 0xffffff00u) | first;
        sem::logic_flags<8>(cpu_, first);
        if (first) {
            const auto checkpoint = runtime_.read16(car + 0xae);
            const auto end = runtime_.read8(wall + 0x0f);
            const auto gate = xtr_wall_gate(static_cast<u8>(checkpoint), first, end);
            cpu_.d[6] = (cpu_.d[6] & 0xffff0000u) | checkpoint;
            sem::cmp<8>(cpu_, checkpoint, first);
            if (gate != XTR_WALL_GATE_BEFORE) {
                cpu_.d[1] = (cpu_.d[1] & 0xffffff00u) | end;
                sem::cmp<8>(cpu_, checkpoint, end);
                if (gate == XTR_WALL_GATE_ADVANCE) {
                    runtime_.write8(car + 0xaf, end);
                    sem::logic_flags<8>(cpu_, end);
                }
            }
            cpu_.pc = 0x913b28;
            return;
        }

        // The sweep saved the proposed X/Z below its caller's return.
        // On a physical hit discard both longs before retrying or exiting.
        cpu_.a[7] += 8;
        const auto response = xtr_wall_response(cpu_.a[6]);
        if (response != XTR_WALL_REBOUND) {
            if (trace_contacts_) ++wall_stops_;
            if (response == XTR_WALL_RESET) call(0x9151f0);
            cpu_.pc = 0x915210; // Original restoration of the last accepted position.
            return;
        }
        if (trace_contacts_) ++wall_rebounds_;

        const auto rebound = xtr_wall_rebound(runtime_.read16(car + 0x64), runtime_.read16(car + 0xc8));
        const auto heading = runtime_.read16(car + 0x5a);
        const auto normal = runtime_.read16(wall + 8);
        const auto move = xtr_race_retry_motion({runtime_.read32(car + 0x6c), runtime_.read32(car + 0x70)},
                                               race_direction(cpu_.a[0], heading),
                                               race_direction(cpu_.a[0], normal), rebound.speed, rebound.residual);
        runtime_.write16(car + 0xc8, rebound.contact_counter);
        runtime_.write16(car + 0x64, rebound.speed);
        runtime_.write16(car + 0x66, rebound.residual);
        runtime_.write16(car + 0x68, normal);
        runtime_.write8(car + 0xb4, 3);
        cpu_.a[6] = 0xfffffffeu;
        cpu_.d[0] = move.position.x;
        cpu_.d[1] = move.position.z;
        cpu_.d[2] = move.vector.z;
        cpu_.d[3] = move.vector.x;
        cpu_.d[4] = (cpu_.d[4] & 0xffff0000u) | (rebound.residual ? move.last_step : 0);
        cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | (rebound.residual ? normal : heading);
        cpu_.x = move.z_carry;
        cpu_.pc = 0x913a62; // Sweep the new path once, with the retry context set.
    }

    void test_car_contact() {
        const auto car = cpu_.a[4], other = cpu_.a[1];
        cpu_.pc = 0x9141a4; // Advance the peer cursor if there is no contact.
        if (car == other) return;
        const auto contact = xtr_car_contact({cpu_.d[0], cpu_.d[1]},
                                             {runtime_.read32(other + 0x6c), runtime_.read32(other + 0x70)},
                                             static_cast<u16>(cpu_.d[4]), runtime_.read16(other + 0x7c));
        if (!contact.overlap) return;

        cpu_.d[5] = contact.distance_squared;
        cpu_.d[2] = contact.z_squared;
        cpu_.d[3] = contact.radius_squared;
        const auto height = xtr_car_height_contact(
            runtime_.read16(car + 0x78), runtime_.read16(car + 0x80),
            runtime_.read16(other + 0x78), runtime_.read16(other + 4),
            runtime_.read16(other + 8), contact.extend);
        if (height.changed_difference)
            cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | height.difference;
        cpu_.x = height.extend;
        if (trace_contacts_ && height.action != XTR_CARS_PASS) ++car_contacts_;
        switch (height.action) {
        case XTR_CARS_PASS: break;
        case XTR_CARS_SAME_LEVEL: cpu_.pc = 0x913fac; break;
        case XTR_CARS_SELF_HIGHER: cpu_.pc = 0x913e94; break;
        case XTR_CARS_HOLD_POSITION: cpu_.pc = 0x915210; break;
        case XTR_CARS_OTHER_DESCENDING: cpu_.pc = 0x913db4; break;
        case XTR_CARS_OTHER_RISING: cpu_.pc = 0x913d98; break;
        }
    }

    void apply_airborne_car_contact(bool self_higher, bool falling) {
        const auto lower = cpu_.a[self_higher ? 1 : 4];
        const auto upper = cpu_.a[self_higher ? 4 : 1];
        const auto old_lower = runtime_.read16(lower + 8);
        const auto old_upper = runtime_.read16(upper + 8);
        const auto impact = xtr_car_air_impact(old_lower, old_upper, runtime_.read16(lower + 4),
                                              runtime_.read16(lower + 0x2c), falling);
        runtime_.write16(lower + 8, impact.lower_vertical);
        if (impact.response != XTR_AIR_CRASH_LOWER) {
            if (trace_contacts_) {
                if (impact.response == XTR_AIR_BOUNCE) ++air_bounces_;
                else ++air_reflections_;
            }
            runtime_.write16(upper + 8, impact.upper_vertical);
            runtime_.write8(lower + 0xb4, 3);
            runtime_.write8(upper + 0xb4, 3);
            cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | impact.transferred;
            cpu_.x = impact.extend;
            sem::logic_flags<8>(cpu_, 3);
            cpu_.pc = 0x915210;
            return;
        }

        if (trace_contacts_) ++air_crashes_;
        runtime_.write16(lower + 4, 20);
        for (u32 offset : {6, 0x78, 0x0a, 0x64, 0x66, 0x6a})
            runtime_.write16(lower + offset, 0);
        runtime_.write8(upper + 0xb4, 12);
        runtime_.write8(0x9202b0, 12);
        runtime_.write8(lower + 0xb4, 4);
        const auto sound_stop = runtime_.read8(lower + 0xb5);
        runtime_.write8(lower + 0xb5, sound_stop | 1);
        sem::logic_flags<8>(cpu_, 4);
        cpu_.z = !(sound_stop & 1);
        cpu_.pc = self_higher ? 0x913f36 : 0x913e20; // Preserve the two collision continuations.
    }

    void test_higher_car_contact() {
        const auto contact = xtr_car_higher_contact(static_cast<u16>(cpu_.d[2]),
                                                    runtime_.read16(cpu_.a[1] + 0x80),
                                                    runtime_.read16(cpu_.a[4] + 8));
        cpu_.d[2] = (cpu_.d[2] & 0xffff0000u) | contact.difference;
        cpu_.x = contact.extend;
        switch (contact.action) {
        case XTR_CARS_PASS: cpu_.pc = 0x9141a4; break;
        case XTR_CARS_SAME_LEVEL: cpu_.pc = 0x913fac; break;
        default: apply_airborne_car_contact(true, contact.action == XTR_CARS_OTHER_DESCENDING); break;
        }
    }

    void exchange_car_impulse() {
        const auto self = cpu_.a[4], other = cpu_.a[1];
        const auto read_impact_car = [&](u32 car) -> XtrImpactCar {
            return {runtime_.read16(car + 0x64), runtime_.read16(car + 0x5a), runtime_.read16(car + 0xc8)};
        };
        const auto a = read_impact_car(self);
        const auto b = read_impact_car(other);
        const auto relative = xtr_car_relative_heading(a.heading, b.heading);
        const auto cosine = runtime_.read16(0x8e2d7c + 0x168 + 2 * static_cast<std::int16_t>(relative));
        const auto impact = xtr_car_impact(a, b, cosine);
        if (trace_contacts_) ++car_impacts_;

        const auto apply_impact = [&](u32 car, const XtrImpactChange& update) {
            if (!update.speed) runtime_.write32(car + 0x3c, 0);
            runtime_.write16(car + 0x64, update.speed);
            runtime_.write16(car + 0x66, update.residual);
            runtime_.write16(car + 0x68, update.residual_heading);
            runtime_.write16(car + 0xc8, update.contact_counter);
            runtime_.write8(car + 0xb4, 3);
        };
        apply_impact(self, impact.self);
        apply_impact(other, impact.other);
        const auto word = [&](unsigned reg, u16 value) {
            cpu_.d[reg] = (cpu_.d[reg] & 0xffff0000u) | value;
        };
        word(2, impact.other.speed);
        cpu_.d[3] = 14;
        word(4, impact.self.braked_half);
        word(5, impact.other.braked_half);
        word(6, impact.self.residual);
        sem::logic_flags<8>(cpu_, 3);
        cpu_.x = a.contact_counter < 2;
        cpu_.pc = 0x915210;
    }

    void begin_level_car_contact() {
        const auto self = cpu_.a[4], other = cpu_.a[1];
        const auto position = [&](u32 car) -> XtrRacePosition {
            return {runtime_.read32(car + 0x6c), runtime_.read32(car + 0x70)};
        };
        const auto contact = xtr_car_level_contact(position(self), position(other), cpu_.a[6],
                                                   runtime_.read16(self + 0x2c), runtime_.read16(other + 0x2c));
        cpu_.d[2] = contact.separation;
        cpu_.x = contact.extend;
        sem::logic_flags32(cpu_, contact.separation);
        if (contact.action == XTR_LEVEL_CLOSE_CRASH) {
            if (trace_contacts_) ++close_crashes_;
            cpu_.pc = 0x91505e; // Existing crash object allocation and finishing state.
            return;
        }
        if (contact.action == XTR_LEVEL_HOLD) {
            cpu_.pc = 0x915210;
            return;
        }
        cpu_.a[6] = 0xffffffffu;
        if (contact.action == XTR_LEVEL_SPIN_SELF || contact.action == XTR_LEVEL_SPIN_OTHER) {
            if (trace_contacts_) ++contact_spins_;
            const auto car = contact.action == XTR_LEVEL_SPIN_SELF ? self : other;
            runtime_.write16(car + 4, 11);
            cpu_.d[0] = 480;
            call(0x91cd50);
            cpu_.d[0] = xtr_car_spin_start(cpu_.d[0]);
            runtime_.write32(car + 6, cpu_.d[0]);
            sem::logic_flags32(cpu_, cpu_.d[0]);
            cpu_.x = 0; // The bounded draw plus $b400 cannot carry.
        }
        cpu_.pc = 0x914038;
    }

    u16 update_ai_route(u32 car, u16 node_count) {
        constexpr u32 random_seed = 0x91cd88;
        const auto seed = runtime_.read32(random_seed);
        struct RouteTables {
            Runtime& ram;
            u32 gates, car;
        } tables{runtime_, runtime_.read32(0x8e1fc2), car};
        auto read_gate = [](void *context, u16 index) -> XtrAiGate {
            const auto& t = *static_cast<RouteTables *>(context);
            const auto offset = arecomp::sign_extend_16(static_cast<u16>(index * 2u)) * 8u;
            const auto node = t.gates + offset;
            return {t.ram.read16(node), t.ram.read16(node + 2), t.ram.read16(node + 4),
                    t.ram.read16(node + 6), t.ram.read16(node + 8), t.ram.read16(node + 10),
                    t.ram.read32(node + 12)};
        };
        auto read_item = [](void *context, u16 index) {
            const auto& t = *static_cast<RouteTables *>(context);
            return t.ram.read8(t.ram.read32(t.car + 0xba) + index);
        };
        XtrAiRoute route{
            .car_x = runtime_.read16(car + 0x6c), .car_z = runtime_.read16(car + 0x70),
            .node = runtime_.read16(car + 0xbe), .node_count = node_count,
            .target_x = 0, .target_z = 0,
            .lane = runtime_.read16(car + 0xc4), .lane_range = runtime_.read16(car + 0xc6),
            .route_confidence = runtime_.read16(car + 0xc8),
            .reverse_ticks = runtime_.read16(car + 0xca), .gate_ticks = runtime_.read16(car + 0xcc),
            .item = runtime_.read16(car + 0x20), .item_chance = runtime_.read16(car + 0xce),
            .controls = 0, .race_ticks = runtime_.read32(0x8e14b6), .seed = seed,
            .items_locked = runtime_.read16(0x90d730) != 0, .replace_item = false,
        };
        const auto action = xtr_ai_route(&route, read_gate, read_item, &tables);
        if (trace_ai_) {
            ai_gate_advances_ += action == XTR_AI_ADVANCE_GATE;
            ai_recoveries_ += action == XTR_AI_RECOVER_ROUTE;
            ai_items_ += (route.controls & 16u) != 0;
        }
        runtime_.write16(car + 0xcc, route.gate_ticks);
        if (route.replace_item) {
            runtime_.write16(car + 0x20, route.item);
            runtime_.write16(car + 0x2c, route.item);
        }
        if (action == XTR_AI_ADVANCE_GATE) runtime_.write16(car + 0xbe, route.node);
        if (action != XTR_AI_HOLD_TARGET) {
            runtime_.write16(car + 0xc0, route.target_x);
            runtime_.write16(car + 0xc2, route.target_z);
            runtime_.write16(car + 0xc4, route.lane);
            runtime_.write16(car + 0xc8, route.route_confidence);
            runtime_.write16(car + 0xca, route.reverse_ticks);
            runtime_.write32(random_seed, route.seed);
        }
        return route.controls;
    }

    u8 drive_ai_car(u32 car, u16 controls) {
        auto read_angle_word = [](void *context, int32_t offset) {
            return static_cast<Frontend *>(context)->runtime_.read16(0x8e38bcu + static_cast<u32>(offset));
        };
        const auto bearing = xtr_ai_bearing(runtime_.read16(car + 0x6c), runtime_.read16(car + 0x70),
                                            runtime_.read16(car + 0xc0), runtime_.read16(car + 0xc2),
                                            read_angle_word, this);
        const auto drive = xtr_ai_drive(bearing, arecomp::read_ram16_68020(runtime_, car + 0x5d),
                                       runtime_.read16(car + 0x64), runtime_.read16(car + 0x4e),
                                       runtime_.read16(car + 0xca), controls);
        if (drive.set_steering) runtime_.write16(car + 0x4c, drive.steering);
        if (drive.set_reverse_ticks) runtime_.write16(car + 0xca, drive.reverse_ticks);
        return static_cast<u8>(drive.controls);
    }

    void update_race_driver_inputs() {
        constexpr u32 car_records = 0x8e16da, car_stride = 0xe2, controller_bytes = 0x912c1e;
        const auto count = runtime_.read16(0x8e1422);
        const auto first_count = runtime_.read16(0x8e1418);
        const auto second_count = runtime_.read16(0x8e141a);
        const bool linked = runtime_.read16(0x8e1414) != 0;
        const XtrDriverInputs input{
            .car_count = count, .local_count = runtime_.read16(0x8e141c),
            .link_first_count = first_count, .link_second_count = second_count,
            .local_controls = cpu_.d[6], .link_controls = linked ? runtime_.read32(0x90ceda) : 0,
            .link_active = linked, .link_remote_first = linked && runtime_.read16(0x8e1416) != 0,
        };
        const auto write_control = [](void *context, u16 slot, u8 controls) {
            static_cast<Runtime *>(context)->write8(controller_bytes + sign_extend_16(slot), controls);
        };
        auto slots = xtr_route_driver_inputs(&input, write_control, &runtime_);
        if (!(slots.next_slot & 0x8000u)) {
            if (const auto nodes = runtime_.read16(0x8e1fa0)) {
                auto ai_interval = runtime_.read16(0x8e153a);
                const bool update = xtr_ai_update_due(&ai_interval);
                runtime_.write16(0x8e153a, ai_interval);
                if (update) {
                    auto car = car_records + car_stride * slots.cars_written;
                    do {
                        const auto controls = update_ai_route(car, nodes);
                        write_control(&runtime_, slots.next_slot, drive_ai_car(car, controls));
                        car += car_stride;
                    } while (slots.next_slot--);
                }
            }
        }

        constexpr u32 effect_owner = 0x903b1a, effect_timer = 0x903b1c;
        if (const auto owner = runtime_.read16(effect_owner); !(owner & 0x8000u)) {
            const auto last_player = static_cast<u16>(first_count + second_count - 1u);
            auto ticks = runtime_.read16(effect_timer);
            if (last_player) {
                auto slot = controller_bytes - 1 + sign_extend_16(count);
                for (u32 player = 0; player <= last_player; ++player, --slot)
                    if (player != owner)
                        runtime_.write8(slot, xtr_reverse_driver_steering(runtime_.read8(slot)));
            }
            const bool expired = xtr_steering_effect_expired(last_player, &ticks);
            if (last_player) runtime_.write16(effect_timer, ticks);
            if (expired) {
                runtime_.write16(effect_owner, 0xffffu);
                const auto car = car_records + sign_extend_16(static_cast<u16>(owner * car_stride));
                runtime_.write16(car + 0x2c, 0);
                runtime_.write16(car + 0x20, 0);
            }
        }
        // The field caller loads its next condition from RAM and the car
        // update reloads its controller byte and car/loop registers.
        cpu_.pc = arecomp::pop_ram32_68020(runtime_, cpu_);
    }

    void draw_race_random() {
        const auto range = static_cast<u16>(cpu_.d[0]);
        auto seed = runtime_.read32(0x91cd88);
        cpu_.d[0] = xtr_race_random(&seed, range);
        runtime_.write32(0x91cd88, seed);
        sem::logic_flags32(cpu_, cpu_.d[0]);
        cpu_.x = range != 1; // The final shift discards the top bit of (range - 1).
    }

    void draw_race_effect_slot() {
        constexpr u16 slots = 12;
        auto seed = runtime_.read32(0x91cd8c);
        const auto index = xtr_race_random(&seed, slots);
        runtime_.write32(0x91cd8c, seed);
        const auto effect = runtime_.read16(0x902358 + index * 2u);
        runtime_.write16(0x902356, effect);
        cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | effect;
        cpu_.d[3] = (u32(static_cast<u16>(seed * slots)) << 16) | index;
        cpu_.d[6] &= 0xffff0000u;
        cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | slots;
        sem::logic_flags16(cpu_, effect);
        cpu_.x = 1;
    }

    void propose_race_position() {
        const auto car = cpu_.a[4];
        constexpr u32 vector_table = 0x8e2d7c;
        const auto speed = static_cast<u16>(cpu_.d[4]);
        const auto residual = runtime_.read16(car + 0x66);
        const auto heading = static_cast<u16>(cpu_.d[5]);
        const auto rear_force_heading = residual ? runtime_.read16(car + 0x68) : 0;
        const auto travel = race_direction(vector_table, heading);
        const auto recoil = residual ? race_direction(vector_table, rear_force_heading) : XtrRaceDirection{};
        const auto result = xtr_race_motion({cpu_.d[0], cpu_.d[1]}, travel, recoil, speed, residual);

        runtime_.write16(car + 0x64, speed);
        if (residual) {
            runtime_.write16(car + 0x66, result.residual);
            cpu_.d[4] = result.last_step; // MULU cleared the upper word.
            cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | rear_force_heading;
        } else {
            cpu_.d[4] &= 0xffff0000u; // Original residual read was zero.
        }
        cpu_.a[0] = vector_table;
        cpu_.d[0] = result.position.x;
        cpu_.d[1] = result.position.z;
        cpu_.d[2] = result.vector.z;
        cpu_.d[3] = result.vector.x;
        cpu_.x = result.z_carry;
        cpu_.pc = xtr::car_contact_dispatch;
    }

    void commit_race_position() {
        const auto car = cpu_.a[4];
        const XtrRacePosition position{cpu_.d[0], cpu_.d[1]};
        const auto heading = runtime_.read16(car + 0x8a);
        const auto rear = xtr_race_rear_point(position, race_direction(cpu_.a[0], heading));
        runtime_.write32(car + 0x6c, position.x);
        runtime_.write32(car + 0x70, position.z);
        runtime_.write32(car + 0x8e, rear.position.x);
        runtime_.write32(car + 0x92, rear.position.z);
        cpu_.d[0] = rear.position.x;
        cpu_.d[1] = rear.position.z;
        cpu_.d[2] = rear.vector.z;
        cpu_.d[3] = rear.vector.x;
        cpu_.d[5] = (cpu_.d[5] & 0xffff0000u) | heading;
        sem::logic_flags32(cpu_, rear.position.z);
        cpu_.x = rear.z_carry;
        cpu_.pc = 0x916ef6;
    }

    bool native() {
        if (race_started_ && xtr::race_port(runtime_, cpu_, race_palette_, race_input_, true)) return true;
        switch (cpu_.pc) {
        case 0x86e272: open_main_menu(); break;
        case 0x86f5b2: open_title_screen(); break;
        case 0x86f674: update_title_screen(); break;
        case dispatcher: case xtr::menu_after_callback: case xtr::menu_finish_pass:
            xtr::dispatch_menu(runtime_, cpu_, menu_memory());
            return true;
        case 0x86e2de: // Finish the active menu pass without a physical display reset.
            runtime_.write32(0x876418, 0xa918);
            runtime_.write32(0x87645a, 0);
            runtime_.write8(0x8768c7, 0xff);
            sem::logic_flags32(cpu_, 0);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x86e30e: {
            const auto leave = runtime_.read8(0x876a7a);
            sem::logic_flags<8>(cpu_, leave);
            if (leave) {
                cpu_.pc = 0x86e2de;
            } else {
                push_ram32_68020(runtime_, cpu_, 0x86e318);
                cpu_.pc = xtr::menu_input_entry;
            }
            return true;
        }
        case 0x86e318:
            push_ram32_68020(runtime_, cpu_, 0x86e31c);
            cpu_.pc = 0x86f30c;
            return true;
        case 0x86f30c: {
            const auto raw = input_.pressed_key ? input_.pressed_key : runtime_.read8(0x8768d0);
            input_.pressed_key = 0;
            cpu_.d[0] = (cpu_.d[0] & 0xffffff00u) | raw;
            sem::cmp<8>(cpu_, raw, 0xff);
            xtr_process_menu_raw_key(menu_memory(), raw);
            break;
        }
        case xtr::menu_input_entry: dispatch_menu_input(); return true;
        case 0x86e344: case 0x86e35a: case 0x86e370: case 0x86e386: case 0x86e3aa:
            xtr_menu_start_input_cooldown(menu_memory());
            sem::logic_flags16(cpu_, 10);
            [[fallthrough]];
        case 0x86e31c:
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::menu_open_entry: case xtr::menu_up_entry: case xtr::menu_down_entry: {
            const bool open = cpu_.pc == xtr::menu_open_entry;
            if (!xtr::place_menu_cursor(cpu_, menu_memory(), open, cpu_.pc == xtr::menu_down_entry))
                throw FatalError{"invalid FrontEnd menu cursor", cpu_.a[0]};
            if (open) {
                art_.clear_text();
                sem::logic_flags32(cpu_, 0);
            }
            cpu_.pc = xtr::menu_draw_entry;
            return true;
        }
        case 0x86e57c: case 0x86e586: case 0x86e590: case 0x86e598:
            activate_menu_option();
            return true;
        case 0x86e5dc:
            cpu_.pc = xtr::menu_draw_entry;
            return true;
        case 0x86e612: case 0x86e62a: case 0x86e642: case 0x86ebde:
            sem::cmp16(cpu_, runtime_.read16(0x876a76), 0);
            if (cpu_.z) {
                cpu_.a[0] = cpu_.pc == 0x86e612 ? 0x876ac8 : cpu_.pc == 0x86e62a ? 0x876b10 :
                            cpu_.pc == 0x86e642 ? 0x876b84 : 0x876a80;
                call(xtr::menu_open_entry);
            }
            break;
        case 0x86ebc2:
            sem::cmp16(cpu_, runtime_.read16(0x876a76), 0);
            if (cpu_.z) {
                call(0x86d96a);
                cpu_.a[0] = 0x876b84;
                call(xtr::menu_open_entry);
            }
            break;
        case 0x86e65a:
            sem::cmp16(cpu_, runtime_.read16(0x876a76), 0);
            if (cpu_.z) {
                xtr_music_stop(&theme_.player);
                call(0x86d15e);
                restart_menu_theme();
            }
            break;
        case 0x86e67a:
            sem::cmp16(cpu_, runtime_.read16(0x876a76), 0);
            if (cpu_.z) runtime_.write8(0x8768c6, 0xff);
            break;
        case 0x86ea84: case 0x871b90: case 0x871bee: case 0x871d42:
        case 0x871db0: case 0x871dd0: case 0x871df0: case 0x871e02:
            change_control_option(cpu_.pc);
            break;
        case 0x871e1e: case 0x871e42: case 0x871e64: case 0x871e88: case 0x871eac:
            control_caption(cpu_.pc);
            break;
        case 0x86eaca: case 0x86eaf6: case 0x86eb04: case 0x86eb3a:
        case 0x86eb7c: case 0x86eb8a: case 0x86eb98: case 0x86eba6: case 0x86ebb4:
            xtr::adjust_setup(cpu_, menu_memory(), static_cast<XtrSetupOption>(
                std::find(xtr::setup_actions.begin(), xtr::setup_actions.end(), cpu_.pc) - xtr::setup_actions.begin()));
            break;
        case 0x86ebf6: case 0x86ec14: case 0x86ec36: case 0x86ec86:
        case 0x86ece0: case 0x86ed00: case 0x86ed22: case 0x86ed44: case 0x86ed66:
            xtr::read_setup_caption(cpu_, menu_memory(), static_cast<XtrSetupOption>(
                std::find(xtr::setup_captions.begin(), xtr::setup_captions.end(), cpu_.pc) - xtr::setup_captions.begin()));
            break;
        case xtr::menu_draw_entry: draw_menu_rows(); break;
        case xtr::menu_measure_text: measure_menu_text(); break;
        case xtr::menu_center_rows: center_menu_rows(); break;
        case xtr::menu_print_text: print_menu_text(); break;
        case xtr::menu_font_entry:
            sem::logic_flags32(cpu_, xtr_menu_select_font(menu_memory(), static_cast<u16>(cpu_.d[2])));
            break;
        case xtr::menu_credits_entry: tick_title_credits(); break;
        case 0x86f5a2: {
            constexpr u32 title_timer = 0x8773ee;
            const auto counter = runtime_.read16(title_timer);
            if (counter) runtime_.write16(title_timer, sem::sub<16>(cpu_, counter, 1));
            else sem::logic_flags16(cpu_, 0);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        }
        case xtr::title_fire_entry: case xtr::results_fire_entry: case xtr::award_fire_entry:
            xtr::poll_menu_fire(cpu_, menu_memory(), cpu_.pc == xtr::title_fire_entry ? XTR_MENU_TITLE_FIRE :
                cpu_.pc == xtr::award_fire_entry ? XTR_MENU_AWARD_FIRE : XTR_MENU_RESULTS_FIRE);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::competition_open: case xtr::competition_after_music: case xtr::competition_opened:
        case xtr::competition_close: case xtr::competition_step: case xtr::competition_step_return:
        case xtr::competition_grid_return: case xtr::competition_begin_script: case xtr::competition_drivers:
        case xtr::competition_open_script: case xtr::competition_select_course:
        case xtr::competition_course_picker: case xtr::competition_preview: case xtr::competition_advance:
            if (!xtr::run_competition(runtime_, cpu_, menu_memory()))
                throw FatalError{"invalid competition sequence", cpu_.pc};
            return true;
        case 0x870ee6: open_track_picker(); break;
        case 0x871018: close_track_picker(); break;
        case 0x87109e:
            if (runtime_.read8(XTR_PICKER_DONE)) close_track_picker();
            else tick_track_picker();
            break;
        case 0x8710ae: tick_track_picker(); break;
        case 0x87118c: redraw_track_picker(); break;
        case xtr::driver_open_entry:
            call(0x86c65a);
            art_.background(xtr::FrontendArt::Scene::Driver);
            call(0x86c674);
            if (!xtr_driver_setup(menu_memory()))
                throw FatalError{"invalid original driver setup", XTR_DRIVER_LOCAL_COUNT};
            sem::logic_flags32(cpu_, 0xd66c);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::driver_leave_entry:
            xtr_leave_driver_menu(menu_memory());
            sem::logic_flags32(cpu_, 0);
            call(0x86c65a);
            call(0x86c674);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::driver_poll_entry:
            if (!xtr::poll_driver_menu(runtime_, cpu_, menu_memory()))
                throw FatalError{"invalid original driver selection", XTR_DRIVER_SELECTED};
            break;
        case xtr::driver_computer_entry:
            xtr::finish_computer_driver_list(cpu_, xtr_fill_computer_drivers(menu_memory()));
            break;
        case xtr::driver_modal_entry:
        case 0x8701de: case 0x8701f0: case 0x870202: case 0x870212: case 0x870218:
        case 0x87022a: case 0x870230: case 0x870232: case 0x870244: case 0x87024a: case 0x87025e:
            if (!xtr::run_driver_menu(runtime_, cpu_, menu_memory()))
                throw FatalError{"invalid original driver selection", XTR_DRIVER_SELECTED};
            return true;
        case 0x870708:
            open_course_preview();
            cpu_.pc = 0x87070c;
            return true;
        case 0x87070c:
            tick_course_preview();
            if (runtime_.read8(XTR_PREVIEW_FINISHED)) {
                close_course_preview();
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            }
            return true;
        case 0x870932: open_course_preview(); break;
        case 0x870a2a: close_course_preview(); break;
        case 0x870a6e: tick_course_preview(); break;
        case 0x871216: print_preview_record(); break;
        case 0x8dce40:
        case 0x90fb24:
            start_race_lifecycle();
            return true;
        case 0x90fb6c: {
            const auto lifecycle = race_lifecycle();
            xtr_race_leave(&lifecycle);
            return_from_race_lifecycle();
            return true;
        }
        case 0x8dd8b6:
            clear_race_keyboard();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x8ddd7e:
            allocate_registered_race_block(cpu_.d[2], runtime_.read32(0x8dd23c));
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x8dde60:
            release_registered_race_block();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x8ddefe:
            release_registered_race_heap();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x918ba0:
            rebuild_road_projection();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x918c9a: import_race_settings(); return true;
        case xtr::race_defaults_entry:
            xtr::seed_race_defaults(cpu_, race_effect_memory());
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::race_art_setup_entry:
            xtr::bind_race_art(cpu_, race_effect_memory(), runtime_.read32(4),
                               [&](bool resume) {
                                   xtr::handoff_race_display(runtime_, cpu_, resume,
                                                             [&] { clear_race_keyboard(); });
                               },
                               [&](u32 entry) { call(entry); });
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x919334: setup_race_course(); return true;
        case 0x91974c: setup_race_grid(); return true;
        case 0x919ace: setup_race_roster(); return true;
        case 0x919d54: stage_race_status_art(); break;
        case 0x919f50:
            setup_race_viewport();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91a1fa:
            initialize_race_draw_workspace();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91a278:
            allocate_race_draw_banks();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91a592:
            clear_race_draw_banks();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91a764:
            bind_race_raster();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91acda:
            exchange_race_draw_banks();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91fa90: prepare_race_sound(); break;
        case 0x91fcf0:
            sem::logic_flags16(cpu_, runtime_.read16(0x912c16));
            if (!cpu_.z) toggle_race_music();
            break;
        case 0x91fcfa: toggle_race_music(); break;
        case 0x91ddb6:
            tick_race_clock();
            return true;
        case 0x91c726:
            tick_countdown();
            return true;
        case xtr::race_hud_entry:
            if (!xtr::update_race_hud(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR race HUD roster", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91dbf6:
            animate_course_palette();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x918994:
            animate_race_dust();
            return true;
        case 0x91841c:
            animate_race_projectiles();
            return true;
        case 0x91844a:
            expire_race_projectile();
            return true;
        case 0x914cfc: case 0x914dda: case 0x914eb0:
            if (!xtr::spawn_projectile_effect(cpu_, race_effect_memory(), cpu_.pc))
                throw FatalError{"invalid XTR transient effect list", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x914f88:
            if (!xtr::emit_car_trail(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR car trail list", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91505e:
            if (!xtr::trigger_car_wreck(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR wreck effect list", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x9151f0:
            xtr::set_quiet_wreck_mode(cpu_, race_effect_memory());
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x915210:
            xtr::clear_car_collision_motion(cpu_, race_effect_memory());
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x917c66: case 0x917cf6:
            if (!xtr::launch_projectile_sprite(cpu_, race_effect_memory(), cpu_.pc == 0x917cf6))
                throw FatalError{"invalid XTR primary sprite list", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x917d8e:
            if (!xtr::allocate_projectile(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR projectile allocation", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::race_best_lap_strip_entry:
            if (!xtr::update_best_lap_strip(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR best-lap summary strip", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x918b6e:
            if (!xtr::mark_primary_sprite_boundary(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR primary sprite boundary", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x915646: case 0x916246:
            if (!xtr::tick_race_item(cpu_, race_effect_memory(), cpu_.pc == 0x916246))
                throw FatalError{"invalid XTR item selection", cpu_.pc};
            return true;
        case 0x9161be:
            if (!xtr::redraw_race_item(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR redraw item", cpu_.pc};
            return true;
        case 0x915c3e: case 0x915d36: case 0x9157da: case 0x916162: {
            const unsigned item = cpu_.pc == 0x915c3e ? 7 : cpu_.pc == 0x915d36 ? 16 : cpu_.pc == 0x9157da ? 19 : 20;
            if (!xtr::fire_item_volley(cpu_, race_effect_memory(), item))
                throw FatalError{"invalid XTR item volley", cpu_.pc};
            return true;
        }
        case 0x91597a: case 0x915ae6: case 0x9156e6: case 0x915b86:
        case 0x915bc0: case 0x91576a: case 0x9158f6: case 0x915df8:
            if (!xtr::fire_single_item(cpu_, race_effect_memory(), static_cast<u16>(cpu_.d[3])))
                throw FatalError{"invalid XTR single item launch", cpu_.pc};
            return true;
        case 0x9159dc:
            if (!xtr::fire_homing_item(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR homing launch", cpu_.pc};
            return true;
        case 0x915e44:
            if (!xtr::tick_planted_item(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR planted item state", cpu_.pc};
            return true;
        case xtr::track_contact_start: case xtr::track_contact_resume: {
            unsigned glances;
            const auto result = xtr::scan_track_contact(cpu_, race_effect_memory(), trace_contacts_ ? &glances : nullptr);
            if (result == XTR_TRACK_UNDERSIDE_CRASH) {
                if (trace_contacts_) ++track_underside_crashes_;
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            }
            if (trace_contacts_) track_glances_ += glances;
            return true;
        }
        case xtr::track_contact_response: {
            XtrTrackResponseKind observed;
            if (!xtr::respond_to_track_contact(cpu_, race_effect_memory(), trace_contacts_ ? &observed : nullptr))
                throw FatalError{"invalid XTR course object response", cpu_.pc};
            if (trace_contacts_) ++track_contacts_[observed];
            return true;
        }
        case 0x9145c4: case 0x9145ce: case 0x914618:
            if (!xtr::primary_item_contact(cpu_, race_effect_memory(), cpu_.pc))
                throw FatalError{"invalid XTR primary contact list", cpu_.pc};
            return true;
        case 0x914666: case 0x914702: case 0x91479e: case 0x9147e8: case 0x91486a: case 0x914906:
            if (!xtr::primary_item_response(cpu_, race_effect_memory(), cpu_.pc,
                                           [&](u32 entry, u32 continuation) { race_phase(entry, continuation); },
                                           [&](auto&, auto) { queue_race_music_notice(); }))
                throw FatalError{"invalid XTR primary item response", cpu_.pc};
            return true;
        case 0x914a1e:
            if (!xtr::raise_primary_debris(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR primary debris list", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x914af6: case 0x914c04:
            if (!xtr::break_track_sprite(cpu_, race_effect_memory(), cpu_.pc == 0x914c04))
                throw FatalError{"invalid XTR trackside debris list", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91fd88:
            queue_race_music_notice();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x9134a0: {
            bool completed;
            if (!xtr::finish_arena(cpu_, race_effect_memory(), completed))
                throw FatalError{"invalid XTR arena finish layout", cpu_.pc};
            if (completed && trace_standings_) ++standings_updates_;
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        }
        case 0x913e20: case 0x913f36: {
            const bool self_higher = cpu_.pc == 0x913f36;
            xtr::credit_arena_car_contact(cpu_, race_effect_memory(), self_higher,
                                          [&](u32 entry, u32 continuation) { race_phase(entry, continuation); },
                                          [&](auto&, auto) { queue_race_music_notice(); });
            cpu_.pc = self_higher ? 0x9141a4 : pop_ram32_68020(runtime_, cpu_);
            return true;
        }
        case 0x91cb38:
            if (!xtr::clear_race_notice_strip(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR notice strip", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x91b634:
            if (!xtr::update_race_edge_markers(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR race edge markers", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x9160c0: case 0x916082: case 0x916130: {
            const unsigned item = cpu_.pc == 0x9160c0 ? 5 : cpu_.pc == 0x916082 ? 6 : 8;
            if (!xtr::start_timed_item(cpu_, race_effect_memory(), item))
                throw FatalError{"invalid XTR timed item", cpu_.pc};
            return true;
        }
        case 0x91601c: xtr::start_item_jump(cpu_, race_effect_memory()); return true;
        case 0x9160f0: xtr::tick_item_jump(cpu_, race_effect_memory()); return true;
        case 0x91603e: xtr::start_held_marker(cpu_, race_effect_memory()); return true;
        case 0x9166e8:
            tick_launch_boost();
            return true;
        case xtr::car_frame_start:
            switch (xtr::begin_car_frame(cpu_, race_effect_memory())) {
            case xtr::CarFrameStatus::error: throw FatalError{"invalid XTR car roster", cpu_.pc};
            case xtr::CarFrameStatus::finished: cpu_.pc = pop_ram32_68020(runtime_, cpu_); break;
            case xtr::CarFrameStatus::running: break;
            }
            return true;
        case xtr::car_driver_start:
            if (!xtr::prepare_car_driver(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR driver index", cpu_.pc};
            push_ram32_68020(runtime_, cpu_, cpu_.d[7]);
            return true;
        case xtr::car_driver_end:
            xtr::finish_car_driver(cpu_, race_effect_memory(), pop_ram32_68020(runtime_, cpu_));
            return true;
        case xtr::car_frame_end: case xtr::car_frame_progress:
            switch (xtr::finish_car_frame(cpu_, race_effect_memory())) {
            case xtr::CarFrameStatus::error: throw FatalError{"invalid XTR extra view", cpu_.pc};
            case xtr::CarFrameStatus::finished: cpu_.pc = pop_ram32_68020(runtime_, cpu_); break;
            case xtr::CarFrameStatus::running: break;
            }
            return true;
        case xtr::extra_view_entry:
            if (!xtr::update_extra_view(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR extra view", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::wrong_way_entry:
            if (!xtr::update_wrong_way(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR wrong-way notice slot", cpu_.pc};
            return true;
        case xtr::scan_race_controls_entry: {
            XtrControlSignals signals{.pot_lines = 0xffff, .parallel_lines = 0xff};
            for (unsigned socket = 0; socket < 2; ++socket) {
                const auto port = input_.port[socket];
                xtr::RaceInput digital;
                digital.set(port & 4, port & 8, port & 1, port & 2,
                            (port & 16) && (socket != 1 || !awaiting_race_release_));
                signals.joystick[socket] = digital.joystick;
                signals.fire[socket] = digital.fire;
                if (port & 32) signals.pot_lines &= socket ? ~0x4000u : ~0x400u;
                constexpr unsigned serial_bits[]{7, 5, 4, 3, 2};
                for (unsigned p = 0; p < 5; ++p)
                    if (port & (32u << p)) signals.serial_pad[socket] |= 1u << serial_bits[p];
            }
            for (unsigned socket = 0; socket < 2; ++socket) {
                const auto port = input_.port[2 + socket];
                signals.parallel_lines ^= (port & 15u) << (socket * 4u);
                signals.parallel_fire[socket] = (port & 16) != 0;
            }
            xtr::sample_race_controls(cpu_, race_effect_memory(), signals);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        }
        case 0x9152a4: tick_throttle(true, 0x915646); return true;
        case 0x915304: tick_throttle(false, 0x915646); return true;
        case 0x91548a: tick_throttle(true, 0x915362); return true;
        case 0x9154ea: tick_throttle(true, 0x9153fa); return true;
        case 0x91554a: tick_throttle(false, 0x915362); return true;
        case 0x9155a8: tick_throttle(false, 0x9153fa); return true;
        case 0x915362: turn_car(true); return true;
        case 0x9153fa: turn_car(false); return true;
        case 0x9162d8: integrate_steering(); return true;
        case xtr::car_motion_dispatch:
            if (!xtr::dispatch_car_motion(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR car motion phase", cpu_.pc};
            return true;
        case xtr::car_flight: case xtr::car_land_bounce:
            xtr::update_car_flight(cpu_, race_effect_memory()); return true;
        case xtr::recovery_rise: case xtr::recovery_wait: case xtr::recovery_delay:
            xtr::update_recovery_hold(cpu_, race_effect_memory()); return true;
        case xtr::recovery_begin:
            if (!xtr::clear_recovery_item(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR recovery item state", cpu_.pc};
            xtr::begin_track_return(cpu_, race_effect_memory()); return true;
        case 0x917ddc:
            if (!xtr::clear_recovery_item(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR recovery item state", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::recovery_travel:
            xtr::update_return_travel(cpu_, race_effect_memory()); return true;
        case xtr::recovery_drop:
            if (!xtr::update_return_drop(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR car descent state", cpu_.pc};
            return true;
        case xtr::recovery_hazard:
            if (!xtr::update_hazard_recovery(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR hazard effect state", cpu_.pc};
            return true;
        case xtr::car_spin: xtr::update_car_spin(cpu_, race_effect_memory()); return true;
        case xtr::car_reset_mode: xtr::reset_car_motion_mode(cpu_, race_effect_memory()); return true;
        case xtr::car_contact_dispatch:
            xtr::dispatch_car_contact(cpu_, race_effect_memory());
            if (cpu_.pc == xtr::car_wall_sweep) push_ram32_68020(runtime_, cpu_, xtr::car_motion_commit);
            return true;
        case 0x916704: follow_race_surface(); return true;
        case 0x9168ea:
            if (!xtr::emit_surface_spray(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR surface particle bank", cpu_.pc};
            cpu_.pc = 0x916b24;
            return true;
        case 0x916b24: apply_ground_effect(); return true;
        case 0x916c24: collect_item_from_surface(); return true;
        case 0x913548: update_race_driver_inputs(); return true;
        case 0x91cfae: snapshot_race_view(); return true;
        case 0x90fd08: render_race_viewports(); return true;
        case 0x913a62: begin_wall_sweep(); return true;
        case 0x913b28: next_wall_record(); return true;
        case 0x913b3a: test_wall_contact(); return true;
        case 0x913c26: respond_to_wall_contact(); return true;
        case 0x913cde: finish_wall_sweep(); return true;
        case 0x913cf6: test_car_contact(); return true;
        case 0x9141a4: {
            const auto next = xtr_next_car_peer(cpu_.a[1], static_cast<u16>(cpu_.d[7]));
            cpu_.a[1] = next.car;
            cpu_.d[7] = (cpu_.d[7] & 0xffff0000u) | next.counter;
            cpu_.pc = next.has_peer ? 0x913cf6 : 0x9141ae;
            return true;
        }
        case 0x914a16:
            cpu_.a[0] = race_effect_memory().vectors;
            break;
        case 0x913d98: apply_airborne_car_contact(false, false); return true;
        case 0x913db4: apply_airborne_car_contact(false, true); return true;
        case 0x913e94: test_higher_car_contact(); return true;
        case 0x913fac: begin_level_car_contact(); return true;
        case 0x914038: exchange_car_impulse(); return true;
        case 0x91cd50: draw_race_random(); break;
        case 0x916e5e: propose_race_position(); return true;
        case 0x916ecc: commit_race_position(); return true;
        case 0x91758a: update_race_progress(); return true;
        case 0x917a04: return_from_standings(false); return true;
        case 0x91923e: export_race_results(); return true;
        case 0x8861f8: load_cup_opponent_presets(); return true;
        case 0x886402: reverse_cup_grid(); return true;
        case 0x87309a: order_cup_points(); return true;
        case 0x873042: score_frontend_results(); return true;
        case 0x86e68e: case 0x86e6a4: case 0x86e6b8: case 0x86e6cc: {
            const u16 players = cpu_.pc == 0x86e68e ? 1 : cpu_.pc == 0x86e6a4 ? 2 : cpu_.pc == 0x86e6b8 ? 3 : 4;
            if (xtr::select_player_count(cpu_, menu_memory(), players) == XTR_PLAYERS_OPEN_MODES)
                call(0x86e486);
            break;
        }
        case 0x86edcc: case 0x86ee12: {
            const auto adjustment = runtime_.read16(0x876a76);
            sem::cmp16(cpu_, adjustment, 0);
            if (adjustment) break;
            const bool arena = cpu_.pc == 0x86ee12;
            if (!arena) {
                u16 slots;
                const auto count = xtr_limit_single_opponents(menu_memory(), &slots);
                cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | count;
                cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | slots;
                cpu_.x = runtime_.read16(menu_preferences + 0xc) >
                         static_cast<u16>(XTR_DRIVER_COUNT - runtime_.read16(menu_preferences + 0xa));
            }
            cpu_.a[0] = arena ? u32(XTR_ARENA_MENU) : 0x876d8c;
            call(0x86e486);
            cpu_.a[0] = menu_preferences;
            runtime_.write16(menu_preferences, arena ? 4 : 3);
            sem::logic_flags16(cpu_, arena ? 4 : 3);
            break;
        }
        case 0x86ed88: case 0x86edaa: {
            const u16 mode = cpu_.pc == 0x86ed88 ? 1 : 2;
            sem::cmp16(cpu_, runtime_.read16(XTR_MENU_OPTION_STEP), 0);
            if (const auto catalogue = xtr_competition_catalogue(menu_memory(), mode)) {
                cpu_.a[0] = catalogue;
                call(xtr::menu_open_entry);
                xtr_commit_competition_mode(menu_memory(), mode);
                cpu_.a[0] = XTR_DRIVER_SETTINGS;
                sem::logic_flags16(cpu_, mode);
            }
            break;
        }
        case 0x86f022:
            if (xtr_begin_arena_selection(menu_memory())) {
                cpu_.a[0] = menu_preferences;
                sem::logic_flags16(cpu_, 3);
            } else sem::cmp16(cpu_, runtime_.read16(XTR_MENU_OPTION_STEP), 0);
            break;
        case 0x86ee4c: case 0x86eea4: case 0x86eef8: case 0x86ef20: case 0x86ef48:
        case 0x86ef88: case 0x86ee8c: case 0x86eee0: case 0x86ef70: case 0x86eff0: {
            const auto option = cpu_.pc == 0x86ee4c ? XTR_PICK_SEASON : cpu_.pc == 0x86eea4 ? XTR_PICK_CUP :
                                cpu_.pc == 0x86eef8 ? XTR_PICK_THREE_WHEELER :
                                cpu_.pc == 0x86ef20 ? XTR_PICK_FUEL_INJECTION :
                                cpu_.pc == 0x86ef48 ? XTR_PICK_TURBO_NUTTER :
                                cpu_.pc == 0x86ef88 ? XTR_PICK_SINGLE_OPPONENTS : XTR_PICK_BACK;
            if (xtr::apply_competition_choice(cpu_, menu_memory(), option)) call(xtr::menu_open_entry);
            break;
        }
        case 0x86efb0:
            xtr::adjust_single_opponents(cpu_, menu_memory());
            break;
        case 0x86f008: {
            u8 digit;
            cpu_.a[0] = xtr_single_opponents_caption(menu_memory(), &digit);
            sem::logic_flags8(cpu_, sem::add<8>(cpu_, digit, '0'));
            break;
        }
        case 0x86f04a: {
            const auto limit = xtr_adjust_arena_limit(menu_memory());
            cpu_.a[0] = menu_preferences;
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | limit.step;
            cpu_.d[1] = (cpu_.d[1] & 0xffff0000u) | limit.limit;
            if (limit.previous != 0x7fff) sem::add<16>(cpu_, limit.previous, limit.step);
            sem::logic_flags16(cpu_, limit.changed ? limit.limit : limit.step);
            break;
        }
        case 0x86f086:
            sem::cmp16(cpu_, runtime_.read16(XTR_MENU_OPTION_STEP), 0);
            if (cpu_.z) {
                cpu_.a[0] = XTR_RACE_MODE_MENU;
                call(0x86e486);
            }
            break;
        case 0x86f09e: {
            cpu_.a[0] = xtr_arena_limit_caption(menu_memory());
            const bool infinite = runtime_.read16(XTR_ARENA_LIMIT) == 0x7fff;
            if (!infinite) cpu_.x = false;
            sem::logic_flags8(cpu_, runtime_.read8(cpu_.a[0] + (infinite ? 8 : 2)));
            break;
        }
        case 0x8739de: case 0x873a04:
            xtr_seed_course_picker(menu_memory());
            sem::logic_flags32(cpu_, runtime_.read32(0x878556));
            break;
        case xtr::driver_start_grid_entry:
            if (!xtr::start_driver_grid(runtime_, cpu_, menu_memory()))
                throw FatalError{"invalid XTR race roster selection", XTR_DRIVER_SELECTED};
            return true;
        case xtr::driver_start_grid_return: cpu_.pc = pop_ram32_68020(runtime_, cpu_); return true;
        case 0x8729b2: open_post_race(); return true;
        case 0x8730ea: poll_post_race(); return true;
        case 0x873284: poll_record_initials(); return true;
        case 0x8734e0: open_finish_screen(XTR_FINISH_AWARD); return true;
        case 0x8736e2: poll_finish_screen(XTR_FINISH_AWARD); return true;
        case 0x873b4c: open_finish_screen(XTR_FINISH_UNQUALIFIED); return true;
        case 0x873c08: poll_finish_screen(XTR_FINISH_UNQUALIFIED); return true;
        case 0x873c68: open_finish_screen(XTR_FINISH_BONUS); return true;
        case 0x873ce0: poll_finish_screen(XTR_FINISH_BONUS); return true;
        case 0x87394a: init_cup_cursor(); return true;
        case 0x873a2a:
            runtime_.write8(cup_opening_grid, 0xff);
            runtime_.write16(cup_round, 0);
            prepare_cup_round();
            return true;
        case 0x873a50: choose_cup_intro(); return true;
        case 0x873a98: show_cup_preview(); return true;
        case 0x873a9c: {
            const auto start = xtr_cup_after_preview(runtime_.read8(menu_cancelled) != 0,
                                                   runtime_.read8(menu_preferences + 0x4a) != 0);
            if (start == XTR_CUP_CANCEL) {
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            } else {
                cpu_.a[0] = menu_preferences;
                if (start == XTR_CUP_RESEED)
                    menu_call_then(0x86d278, 0x873ab8);
                else
                    set_cup_grid();
            }
            return true;
        }
        case 0x873ab8: set_cup_grid(); return true;
        case 0x873ad2: start_cup_race(); return true;
        case 0x873ad6:
            runtime_.write8(cup_opening_grid, 0);
            if (runtime_.read8(menu_cancelled))
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            else
                menu_call_then(0x8729b2, 0x873ae8);
            return true;
        case 0x873ae8: finish_cup_round(); return true;
        case 0x873b28:
        case 0x873b4a: cpu_.pc = pop_ram32_68020(runtime_, cpu_); return true;
        case 0x885f62: set_single_opponents(); return true;
        case 0x873f54: start_single_race(); return true;
        case 0x873f92: menu_call_then(0x8740d6, 0x873f96); return true;
        case 0x873f70: case 0x873f96:
            if (runtime_.read8(menu_cancelled))
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            else
                menu_call_then(0x8729b2, cpu_.pc == 0x873f96 ? 0x873fa2 : 0x873f7c);
            return true;
        case 0x873f7c: case 0x873fa2:
            // The Results Fire press belongs to that screen, not the picker.
            awaiting_menu_confirm_release_ |= (runtime_.read32(0x878b32) & 16) != 0;
            cpu_.a[1] = xtr_reopen_course_picker(menu_memory(), cpu_.pc == 0x873fa2);
            sem::logic_flags32(cpu_, cpu_.a[1]);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x8740d6:
            if (xtr_menu_prepare_race(menu_race_service, this))
                start_prepared_menu_race();
            else
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x874162: start_prepared_menu_race(); return true;
        case 0x874194: restore_menu_after_race(); return true;
        case 0x874206: cpu_.pc = pop_ram32_68020(runtime_, cpu_); return true;
        case 0x874208: show_race_launch_error(); return true;
        case 0x8742b2:
            call(0x86f788);
            if (runtime_.read8(0x877a51)) {
                runtime_.write32(0x876418, 0xa918);
                runtime_.write8(menu_cancelled, 0xff);
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            }
            return true;
        case 0x875d4a:
            clear_race_frontend_keys();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::sample_start_grid:
        case xtr::broadcast_start_cue:
        case xtr::install_start_palette:
        case xtr::restore_start_palette:
        case xtr::show_start_signal:
        case xtr::clear_start_signal:
            if (!xtr::run_start_signal_action(cpu_, race_effect_memory()))
                throw FatalError{"invalid XTR start signal or launch grid", cpu_.pc};
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::race_pause_stick_entry:
            xtr::decode_pause_stick(cpu_, race_input_.joystick);
            cpu_.pc = runtime_.pop32(cpu_);
            return true;
        case xtr::race_key_entry: poll_race_key(); return true;
        case 0x912732: case 0x9127a0:
            xtr_select_pause_row(race_effect_memory(), cpu_.pc == 0x912732 ? -1 : 1);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x912952: dispatch_pause_option(XTR_PAUSE_LEFT); return true;
        case 0x912968: dispatch_pause_option(XTR_PAUSE_RIGHT); return true;
        case 0x91297e: dispatch_pause_option(XTR_PAUSE_FIRE); return true;
        case XTR_PAUSE_PREVIOUS: case XTR_PAUSE_NEXT:
            xtr_change_pause_option(race_effect_memory(), cpu_.pc);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case XTR_PAUSE_TOGGLE: toggle_pause(); return true;
        case XTR_PAUSE_EXIT:
            sem::logic_flags16(cpu_, xtr_request_race_exit(race_effect_memory()) ? 1 : 0);
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::pause_open_entry:
            sem::logic_flags32(cpu_, xtr_open_pause_menu(race_effect_memory()));
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::pause_colors_entry:
            xtr_restore_pause_colors(race_effect_memory());
            cpu_.a[0] = 0x91f56a;
            sem::logic_flags16(cpu_, runtime_.read16(0x91f57c));
            cpu_.pc = xtr::pause_rebuild_entry;
            return true;
        case xtr::pause_rebuild_entry: refresh_race_viewport(); return true;
        case xtr::build_display_scratch_entry:
            build_display_scratch();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::fill_gradient_scratch_entry:
            fill_gradient_scratch();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case xtr::race_field_wait:
            start_race_render_field();
            return true;
        case 0x91cc54:
            resume_after_race_publication();
            return true;
        case xtr::race_publish:
            finish_race_publication();
            return true;
        case 0x91cb78:
            enter_race_scene();
            return true;
        case 0x91cbfe:
            cpu_.a[6] = 0xdff000;
            set_race_scene_display(false);
            stop_race_module();
            finish_race_scene();
            return true;
        case 0x91fc54:
            stop_race_module();
            cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            return true;
        case 0x9fb3d4: {
            // Unwind the matching RunSeg call frame. The Race's own cleanup
            // and result writes have already run in the static fragment.
            for (unsigned i = 4; i <= 7; ++i) cpu_.d[i] = runtime_.pop32(cpu_);
            race_audio_.reset();
            services_->release_race_program(cpu_);
            for (auto& reg : cpu_.d) reg = runtime_.pop32(cpu_);
            for (unsigned i = 0; i <= 6; ++i) cpu_.a[i] = runtime_.pop32(cpu_);
            cpu_.pc = sem::add<32>(cpu_, runtime_.pop32(cpu_), 4);
            race_started_ = false;
            return true;
        }
        case 0x91ca64: { // Set the timed player message slot, without drawing legacy hardware sprites.
            const auto kind = static_cast<u16>(cpu_.d[4]);
            sem::logic_flags16(cpu_, kind);
            if (!xtr_publish_driver_notice(race_effect_memory(), static_cast<u16>(cpu_.d[7]), kind,
                                          static_cast<u16>(cpu_.d[5]), static_cast<u16>(cpu_.d[6])))
                throw FatalError{"invalid Race message player", cpu_.pc};
            break;
        }
        case 0x91cad0: { // Clear the same slot when the original effect timer expires.
            u16 previous;
            if (!xtr_remove_driver_notice(race_effect_memory(), static_cast<u16>(cpu_.d[7]), &previous))
                throw FatalError{"invalid Race message player", cpu_.pc};
            sem::logic_flags16(cpu_, previous);
            break;
        }
        case 0x91fdb6:
            // Both IRQ callers treat the scheduler registers as scratch.
            // The active IRQ runs the field clock next; the paused IRQ
            // restores its saved registers immediately after this call.
            cpu_.z = !(runtime_.read8(0x920300) & 2);
            if (!cpu_.z) {
                race_audio_.update(runtime_);
                cpu_.a[6] = 0xdff000;
            }
            break;
        case 0x92010e: // Publish the original sound-effect voices without DMA or a CIA timer.
            race_audio_.commit(runtime_);
            cpu_.a[6] = 0xdff000;
            break;
        case 0x9fb5dc: // Select the witnessed 68020 renderer profile, skipping the displaced instruction tail.
            cpu_.d[0] = 4;
            cpu_.pc = runtime_.pop32(cpu_) + 4;
            return true;
        case 0x9fbb36: release_track_chunks(); return true;
        case 0x9fc7d6: load_track_tiles(); return true;
        case xtr::FrontendServices::racing_library - 0x42: // Register the course service's caller.
            xtr_register_track_session(track_memory(cpu_.a[6] + 0x364, 12), cpu_.a[0], cpu_.a[1], cpu_.a[2]);
            sem::logic_flags32(cpu_, cpu_.a[2]);
            break;
        case xtr::FrontendServices::racing_library - 0x48: // Prepared race preferences pointer.
            cpu_.d[0] = runtime_.read32(xtr::FrontendServices::racing_library + 0x364);
            cpu_.pc = runtime_.pop32(cpu_);
            return true;
        case xtr::FrontendServices::racing_library - 0x54: // Load the selected track resources.
            library_service(0x9fc7d6);
            return true;
        case xtr::FrontendServices::racing_library - 0x5a: load_course_sound(); return true;
        case xtr::FrontendServices::racing_library - 0x1e: open_course(); return true;
        case xtr::FrontendServices::racing_library - 0x24: // Release the selected course's resources.
            library_service(0x9fbb36);
            return true;
        case 0x86d278: {
            const auto seed = xtr_reseed_preferences(menu_memory(), boot_entropy, this);
            cpu_.x = seed.carry;
            sem::logic_flags16(cpu_, seed.value);
            break;
        }
        case 0x87bfaa: {
            const auto limit = static_cast<u16>(cpu_.d[0]);
            if (!limit) throw FatalError{"invalid zero bound for XTR FrontEnd random word", cpu_.pc};
            const auto draw = xtr_frontend_random(menu_memory(), boot_entropy(this), limit);
            cpu_.d[0] = (cpu_.d[0] & 0xffff0000u) | draw.value;
            cpu_.x = draw.carry;
            sem::logic_flags16(cpu_, draw.value);
            break;
        }
        case 0x86c65a: break;
        case 0x86d266:
            xtr_menu_theme_release(&theme_);
            call(0x86c674);
            break;
        case 0x86d96a:
            xtr_default_preferences(menu_memory(), boot_entropy, this);
            cpu_.a[0] = menu_preferences;
            sem::logic_flags32(cpu_, 0x877f22);
            break;
        case 0x86d15e:
            xtr_save_setup(menu_memory(), write_setup, this);
            call(0x86c674);
            break;
        case 0x86ce24: load_race_module(); break;
        case 0x86cf4e:
            release_race_module_asset();
            cpu_.a[6] = 0xdff000;
            break;
        case 0x86c674: // Leaving a modal routine resets the input buffer.
            runtime_.write8(0x8785f1, 0);
            cpu_.a[6] = 0xdff000;
            xtr_clear_menu_input(menu_memory());
            cpu_.x = false;
            sem::logic_flags<8>(cpu_, 0xff);
            break;
        case xtr::FrontendServices::racing_library - 0x4e: {
            using Scene = xtr::FrontendArt::Scene;
            if (cpu_.a[0] == XTR_BOOT_MENU_ART) art_.background(Scene::Menu);
            else throw FatalError{"unknown native FrontEnd background source", cpu_.a[0]};
            break;
        }
        case 0x87b5ce: { // Standalone glyph writes used by a few original callers.
            const auto font = runtime_.read32(0x876630);
            const auto style = runtime_.read32(0x87b5ca) - font;
            if (style % 0xa00 || !art_.glyph(static_cast<u8>(cpu_.d[0]),
                    static_cast<u16>(cpu_.d[1]), static_cast<u16>(cpu_.d[2]), style / 0xa00))
                throw FatalError{"unsupported native FrontEnd glyph", cpu_.pc};
            break;
        }
        case 0x87b6e2:
            art_.clear_text();
            sem::logic_flags32(cpu_, 0);
            break;
        case 0x86f118:
            if (!art_.buttons(static_cast<u16>(cpu_.d[0]), static_cast<u16>(cpu_.d[1])))
                throw FatalError{"unsupported native FrontEnd button", cpu_.pc};
            break;
        case 0x873984:
            xtr_load_season_schedule(menu_memory());
            cpu_.a[1] = runtime_.read32(XTR_SEASON_COURSE_LIST);
            cpu_.a[0] = cpu_.a[1] - 0x22;
            cpu_.a[2] = runtime_.read32(XTR_SEASON_LEG_LIST);
            cpu_.d[0] = static_cast<u32>(runtime_.read16(XTR_SEASON_CUP)) * 0x2f2u;
            sem::logic_flags32(cpu_, cpu_.a[1]);
            break;
        case 0x8862fa:
            xtr_season_tune_opponents(menu_memory(), static_cast<u16>(cpu_.d[0]),
                static_cast<u16>(cpu_.d[1]), static_cast<u16>(cpu_.d[2]));
            break;
        case 0x873d1c: case 0x873d38: case 0x873d66: case 0x873d90: case 0x873d94: case 0x873da8:
        case 0x873dba: case 0x873dde: case 0x873e2c: case 0x873e56: case 0x873e84: case 0x873e88:
        case 0x873e8c: case 0x873e8e: case 0x873ea2: case 0x873ed0: case 0x873ede: case 0x873eea:
            step_season();
            return true;
        case 0x87156a:
            open_season_garage();
            cpu_.pc = 0x87156e;
            return true;
        case 0x87156e:
            tick_season_garage();
            if (runtime_.read8(XTR_GARAGE_DONE)) {
                close_season_garage();
                cpu_.pc = pop_ram32_68020(runtime_, cpu_);
            }
            return true;
        case 0x871462: open_season_garage(); break;
        case 0x871526: close_season_garage(); break;
        case 0x87157e: tick_season_garage(); break;
        case 0x8716ca: redraw_season_garage(); break;
        case 0x8719c4: case 0x871a02: case 0x871a40: case 0x871a7e: case 0x871ac0: {
            const auto entry = cpu_.pc;
            const auto upgrade = entry == 0x8719c4 ? XTR_GARAGE_ENGINE : entry == 0x871a02 ? XTR_GARAGE_TYRES :
                                 entry == 0x871a40 ? XTR_GARAGE_BRAKES : entry == 0x871a7e ? XTR_GARAGE_POINTS :
                                 XTR_GARAGE_TURBO;
            if (xtr_buy_season_upgrade(menu_memory(), upgrade)) redraw_season_garage();
            break;
        }
        case 0x871b08:
            if (xtr_next_garage_driver(menu_memory())) select_garage_menu();
            break;
        case xtr::FrontendServices::exec_base - 0x27c: // No guest instruction cache.
        case 0x870d8c: // Track preview title frame.
            break;
        case 0x9fb2dc:
            begin_race();
            return true;
        default:
            return false;
        }
        cpu_.pc = runtime_.pop32(cpu_);
        return true;
    }

    GuestMemory ram_;
    Runtime runtime_;
    xtr::FrontendArt art_;
    fs::path art_path_;
    M68kState cpu_{};
    std::unique_ptr<xtr::FrontendServices> services_;
    std::vector<u8> race_bytes_;
    std::optional<xtr::ProgramImage> race_image_;
    bool race_started_ = false;
    bool saved_on_exit_ = false;
    bool awaiting_race_release_ = true;
    bool awaiting_menu_confirm_release_ = false;
    bool trace_items_ = false;
    bool trace_translated_ = false;
    std::map<u32, u64> translated_blocks_;
    xtr::RaceInput race_input_;
    XtrControlEditor control_editor_{};
    XtrInputFrame input_{};
    XtrPostRacePage post_race_page_ = XTR_POST_UNSUPPORTED;
    XtrInitials initials_{};
    xtr::RaceAudio race_audio_;
    std::vector<u8> theme_bytes_;
    XtrMenuTheme theme_{};
    XtrMusic race_music_{};
    xtr::Palette race_palette_{};
    std::optional<xtr::LiveRaceDisplay> race_display_;
    std::vector<u8> race_frame_;
    unsigned race_frames_ = 0;
    unsigned wall_contacts_ = 0;
    unsigned wall_rebounds_ = 0;
    unsigned wall_stops_ = 0;
    std::array<unsigned, XTR_TRACK_RESPONSE_COUNT> track_contacts_{};
    unsigned track_glances_ = 0, track_underside_crashes_ = 0;
    unsigned car_contacts_ = 0;
    unsigned car_impacts_ = 0;
    unsigned air_bounces_ = 0;
    unsigned air_reflections_ = 0;
    unsigned air_crashes_ = 0;
    unsigned close_crashes_ = 0;
    unsigned contact_spins_ = 0;
    bool trace_contacts_ = false;
    unsigned ai_gate_advances_ = 0;
    unsigned ai_recoveries_ = 0;
    unsigned ai_items_ = 0;
    bool trace_ai_ = false;
    bool trace_renderer_ = false;
    unsigned backdrop_clears_ = 0, panorama_draws_ = 0, tall_panoramas_ = 0, dense_panoramas_ = 0;
    unsigned ground_rows_ = 0;
    unsigned scene_cars_ = 0, scene_effects_ = 0, scene_objects_ = 0;
    std::vector<XtrSceneEntry> race_scene_;
    unsigned sprites_drawn_ = 0, sprites_mirrored_ = 0;
    bool trace_standings_ = false;
    unsigned standings_updates_ = 0;
    unsigned forward_gates_ = 0, backward_gates_ = 0, completed_laps_ = 0, human_finishes_ = 0;
    unsigned result_rollouts_ = 0, primary_results_ = 0, alternate_results_ = 0;
    unsigned cup_presets_ = 0, cup_grid_reversals_ = 0, cup_podium_orders_ = 0;
    unsigned race_exports_ = 0, deferred_drivers_ = 0;
    std::array<std::vector<u16>, 3> ground_order_;
};

void screenshot(const fs::path& out, const xtr::Screen& screen) {
    std::ofstream file(out, std::ios::binary);
    file << "P6\n" << xtr::width << ' ' << xtr::screen_height << "\n255\n";
    for (const auto colour : screen) {
        const char rgb[]{static_cast<char>(colour >> 16), static_cast<char>(colour >> 8),
                         static_cast<char>(colour)};
        file.write(rgb, sizeof rgb);
    }
    if (!file) throw std::runtime_error("Could not write frontend screen " + out.string());
}

unsigned number(const char* value) {
    const std::string_view text(value);
    unsigned result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || result > 50000)
        throw std::runtime_error("Invalid FrontEnd playback field");
    return result;
}

std::runtime_error sdl_error(const char* reason) {
    return std::runtime_error(std::string(reason) + " - " + SDL_GetError());
}

fs::path utf8_path(std::string_view bytes) {
    return fs::path(std::u8string(bytes.begin(), bytes.end()));
}

fs::path persistent_save_dir() {
    const std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("Retro Foundry", "XTR"), SDL_free);
    if (!path) {
        std::fprintf(stderr, "Could not locate XTR's save directory - %s\n", SDL_GetError());
        return {};
    }
    return utf8_path(path.get());
}

void retain_crash_report(const fs::path& directory, const Frontend* frontend,
                          std::string_view reason, std::optional<u32> address = {}) noexcept {
    if (directory.empty() || !frontend) return;
    try {
        fs::create_directories(directory);
        const auto path = directory / "last-crash.txt";
        std::ofstream out(path, std::ios::trunc);
        out << "XTR crash report (v1)\n" << "Error: " << reason;
        if (address) out << " at $" << std::hex << *address << std::dec;
        out << '\n';
        frontend->write_crash_context(out);
        out.close();
        if (!out) throw std::runtime_error("could not write last-crash.txt");
        const auto display_path = path.u8string();
        std::fprintf(stderr, "Saved XTR crash report to %s\n", reinterpret_cast<const char*>(display_path.c_str()));
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Could not save XTR crash report - %s\n", error.what());
    }
}

class SdlView {
public:
    SdlView() : view_(xtr_sdl_view_create("Ultimate XTreme Racing | Arrows and Space",
                                        xtr::width, xtr::screen_height), xtr_sdl_view_destroy) {
        if (!view_) throw sdl_error("Create XTR display");
    }

    void show(const xtr::Screen& screen) {
        if (!xtr_sdl_view_present(view_.get(), screen.data()))
            throw sdl_error("Present chunky XTR frame");
    }

    XtrInputFrame input(u8 key_edge) const { return xtr_sdl_input(view_.get(), key_edge); }

    void gamepad(u32 id, bool added) { xtr_sdl_gamepad_change(view_.get(), id, added); }

private:
    std::unique_ptr<XtrSdlView, decltype(&xtr_sdl_view_destroy)> view_;
};

class SdlAudio {
public:
    SdlAudio() {
        initialized_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
        if (initialized_) {
            SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
            const SDL_AudioSpec wanted{SDL_AUDIO_S16, 2, xtr::RaceAudio::sample_rate};
            stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &wanted, nullptr, nullptr));
        }
        const xtr::RaceAudio::Field silence{};
        // The convenience stream opens paused. Keep the original one-field lead.
        if (!stream_ || !SDL_PutAudioStreamData(stream_.get(), silence.data(), sizeof(silence)) ||
            !SDL_ResumeAudioStreamDevice(stream_.get())) {
            std::fprintf(stderr, "XTR audio device unavailable - %s\n", SDL_GetError());
            stream_.reset();
        }
    }
    ~SdlAudio() {
        stream_.reset(); // Also closes the device owned by the convenience stream.
        if (initialized_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    SdlAudio(const SdlAudio&) = delete;
    SdlAudio& operator=(const SdlAudio&) = delete;

    void tick(Frontend& frontend) {
        if (!stream_) return;
        const bool playing = frontend.race_started();
        if (playing_ && !playing && !SDL_ClearAudioStream(stream_.get())) {
            stop();
            return;
        }
        playing_ = playing;
        auto field = frontend.mix_race_audio();
        const auto music = frontend.mix_music();
        for (std::size_t i = 0; i < field.size(); ++i)
            field[i] = static_cast<std::int16_t>(std::clamp(int(field[i]) + music[i], -32768, 32767));
        const int queued = SDL_GetAudioStreamQueued(stream_.get());
        // Bound latency even when the render loop catches up after a delay.
        if (queued < 0 || (queued <= static_cast<int>(2 * sizeof(field)) &&
                          !SDL_PutAudioStreamData(stream_.get(), field.data(), sizeof(field))))
            stop();
    }

private:
    void stop() {
        std::fprintf(stderr, "XTR audio output stopped - %s\n", SDL_GetError());
        stream_.reset();
    }
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream_{nullptr, SDL_DestroyAudioStream};
    bool initialized_{};
    bool playing_{};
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
    xtr::Screen screen;
    unsigned i = 0, race_presents = 0;
    std::optional<SdlView> view;
    if (present) view.emplace();
    std::ofstream audio, music_audio, music_state;
    bool capture_tiles = std::getenv("XTR_TEST_TRACK_TILES") != nullptr;
    bool capture_sound_bank = std::getenv("XTR_TEST_COURSE_SOUND") != nullptr;
    const bool capture_projection = std::getenv("XTR_TEST_RACE_PROJECTION") != nullptr;
    const bool capture_setup = std::getenv("XTR_TEST_RACE_SETUP") != nullptr;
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
    auto write_pcm = [](std::ofstream& stream, const xtr::RaceAudio::Field& pcm) {
        std::array<u16, xtr::RaceAudio::Field{}.size()> bytes;
        std::transform(pcm.begin(), pcm.end(), bytes.begin(), [](auto sample) {
            return SDL_Swap16LE(static_cast<u16>(sample));
        });
        stream.write(reinterpret_cast<const char*>(bytes.data()), sizeof(bytes));
        if (!stream) throw std::runtime_error("Could not write XTR PCM capture");
    };
    for (unsigned field = start + 1; i < frames.size(); ++field) {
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
            (controls.key[0x45] ? Frontend::escape_key : 0) | (controls.key[0x5f] ? Frontend::help_key : 0));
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
        if (capture_setup && !was_racing && frontend.race_started()) {
            frontend.save_race_setup_witness(output / ("race-setup-" + std::to_string(field) + ".bin"));
            frontend.save_race_lifecycle_witness(output / ("race-open-" + std::to_string(field) + ".bin"));
        }
        if (capture_setup && frontend.race_started() &&
            (!was_racing || (was_paused && !frontend.race_paused())))
            frontend.save_race_viewport_witness(output / ("viewport-" + std::to_string(field) + ".bin"));
        if (capture_setup && was_racing && !frontend.race_started()) {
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
        const bool show = view && (!frontend.race_started() || frontend.race_paused() ||
                                   frontend.race_frames() != previous_frame);
        if (capture || show) frontend.compose(screen);
        if (show) {
            SDL_PumpEvents();
            view->show(screen);
            if (frontend.race_started()) ++race_presents;
        }
        if (capture) {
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
                frontend.save_race_frame(output / ("road-" + std::to_string(field) + ".idx"));
                frontend.save_race_telemetry(output / ("race-" + std::to_string(field) + ".json"));
            } else {
                frontend.save_track_witness(output / ("track-" + std::to_string(field) + ".bin"));
            }
            screenshot(output / ("frame-" + std::to_string(field) + ".ppm"), screen);
            std::printf("Field %u, state %u, callback $%08x, menu $%08x, PC $%08x\n", field,
                        frontend.state(), frontend.callback(), frontend.menu(), frontend.pc());
            ++i;
        }
    }
    if (view) std::printf("%u Race frames presented through SDL\n", race_presents);
    frontend.write_translated_blocks(output);
    frontend.report_race_probes();
    std::printf("%u Race frames. Executed %llu translated blocks with no interpreter or chipset\n",
                frontend.race_frames(),
                static_cast<unsigned long long>(frontend.blocks()));
}

void play(Frontend& frontend, unsigned limit) {
    SdlView view;
    SdlAudio audio;
    auto deadline = SDL_GetTicks();
    xtr::Screen screen;
    u8 key_edge = 0;
    for (unsigned frames = 0; !frontend.exited() && (!limit || frames < limit);) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                frontend.shutdown();
                return;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && !key_edge)
                key_edge = xtr_sdl_raw_key(event.key.scancode);
            if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED)
                view.gamepad(event.gdevice.which, event.type == SDL_EVENT_GAMEPAD_ADDED);
        }
        const auto now = SDL_GetTicks();
        if (now < deadline) {
            SDL_Delay(static_cast<Uint32>(std::min<Uint64>(deadline - now, 2)));
            continue;
        }
        const auto previous_race_frame = frontend.race_frames();
        frontend.tick(view.input(key_edge));
        key_edge = 0;
        audio.tick(frontend);
        deadline = std::max(deadline + 20, now);
        ++frames;
        if (frontend.race_started() && !frontend.race_paused() && previous_race_frame == frontend.race_frames()) continue;
        frontend.compose(screen);
        view.show(screen);
    }
}

void probe_controller(Frontend& frontend, unsigned start, unsigned end, bool present) {
    if (end <= start) throw std::runtime_error("Invalid XTR controller probe field range");
    xtr::Screen screen;
    std::optional<SdlView> view;
    if (present) view.emplace();
    frontend.controller_probe(start);
    for (unsigned field = start + 1; field <= end; ++field) {
        unsigned input = 0;
        const auto read = std::scanf("%u", &input);
        if (read == EOF) return;
        if (read != 1 || input > 127) throw std::runtime_error("Invalid XTR controller probe mask");
        const auto previous = frontend.race_frames();
        try {
            frontend.tick(static_cast<u8>(input));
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

int main(int argc, char** argv) {
    SDL_SetMainReady(); // Keep the console entry point used by the replay tools.
    const bool present = argc > 1 && std::string_view(argv[argc - 1]) == "--present";
    if (present) --argc;
    const bool bundled = argc == 1 || (argc == 3 && std::string_view(argv[1]) == "--window-frames");
    const bool window = bundled || argc == 4 || (argc == 6 && std::string_view(argv[4]) == "--window-frames");
    const bool playback = argc >= 9 && std::string_view(argv[4]) == "--replay";
    const bool probe = argc == 7 && std::string_view(argv[4]) == "--controller-probe";
    if ((!window && !playback && !probe) || (present && !playback && !probe)) {
        std::fputs("Usage: xtr_frontend [FrontEnd.xtrp ASSET_DIR ART_DIR] "
                   "[--window-frames N | --replay INPUT START OUTPUT FIELD ... [--present] | "
                   "--controller-probe START END [--present]]\n", stderr);
        return 2;
    }
    fs::path save;
    std::unique_ptr<Frontend> frontend;
    try {
        if (bundled) {
            const char* base = SDL_GetBasePath();
            if (!base) throw sdl_error("Find bundled XTR data");
            const fs::path data = utf8_path(base) / "data";
            if (argc == 1) save = persistent_save_dir();
            frontend = std::make_unique<Frontend>(data / "FrontEnd.xtrp", data / "assets", data / "art", false, save);
            play(*frontend, argc == 3 ? number(argv[2]) : 0);
            return 0;
        }
        if (playback || probe) {
            if (const auto* path = std::getenv("XTR_TEST_SAVE_DIR")) save = utf8_path(path);
        } else if (window && argc == 4) save = persistent_save_dir();
        frontend = std::make_unique<Frontend>(argv[1], argv[2], argv[3], playback || probe, save);
        if (playback) replay(*frontend, argc, argv, present);
        else if (probe) probe_controller(*frontend, number(argv[5]), number(argv[6]), present);
        else play(*frontend, argc == 6 ? number(argv[5]) : 0);
        return 0;
    } catch (const FatalError& error) {
        std::fprintf(stderr, "%s at $%08x\n", error.reason, error.address);
        retain_crash_report(save, frontend.get(), error.reason, error.address);
    } catch (const GuestFault& fault) {
        std::fprintf(stderr, "Unexpected FrontEnd memory access at $%08x\n", fault.address);
        retain_crash_report(save, frontend.get(), fault.read ? "Invalid guest read" : "Invalid guest write", fault.address);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        retain_crash_report(save, frontend.get(), error.what());
    }
    return 1;
}
