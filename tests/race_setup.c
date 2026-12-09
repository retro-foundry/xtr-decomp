#include "race_setup.h"

#include <stdlib.h>

static bool check_grid(void)
{
    static const struct {
        uint16_t heading;
        uint32_t camera_x, camera_z, second_x, second_z, third_x, third_z;
    } cases[] = {
        {0,   0x03000000, 0x06a60000, 0x02800000, 0x06800000, 0x03000000, 0x07000000},
        {180, 0x025a0000, 0x06000000, 0x02800000, 0x05800000, 0x02000000, 0x06000000},
        {360, 0x03000000, 0x055a0000, 0x03800000, 0x05800000, 0x03000000, 0x05000000},
        {540, 0x03a60000, 0x06000000, 0x03800000, 0x06800000, 0x04000000, 0x06000000},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        XtrStartPose origin = {0x03000000, 0x06000000, cases[i].heading};
        XtrStartGrid grid = xtr_start_grid(origin);
        const XtrGridPlacement arena = xtr_start_pose(origin);
        const XtrGridPlacement first = xtr_next_grid_place(&grid);
        const XtrGridPlacement second = xtr_next_grid_place(&grid);
        const XtrGridPlacement third = xtr_next_grid_place(&grid);
        if (first.position.x != origin.x || first.position.z != origin.z ||
            first.cell_x != 384 || first.cell_z != 768 ||
            first.camera_x != cases[i].camera_x || first.camera_z != cases[i].camera_z ||
            first.fixed_heading != (uint32_t)origin.heading << 10 ||
            arena.camera_x != first.camera_x || arena.camera_z != first.camera_z ||
            second.position.x != cases[i].second_x || second.position.z != cases[i].second_z ||
            third.position.x != cases[i].third_x || third.position.z != cases[i].third_z)
            return false;
    }
    return true;
}

static bool check_viewports(void)
{
    // Original height table at $8df34c.
    const uint16_t heights[XTR_VIEW_PROFILES] = {26, 32, 42, 50, 64, 80, 128, 100};
    XtrViewProfile profiles[XTR_VIEW_PROFILES] = {
        [3] = {.horizon = 42, .camera_height = 45, .width = 128, .panorama = 1,
               .horizontal_step = 1, .vertical_step = 1, .frame_cap = 3},
        [4] = {.horizon = 42, .camera_height = 45, .width = 320, .panorama = 1,
               .horizontal_step = 2, .vertical_step = 2, .frame_cap = 1},
        [6] = {.horizon = 96, .camera_height = 90, .width = 320, .panorama = 1,
               .horizontal_step = 2, .vertical_step = 1, .frame_cap = 2},
    };
    const XtrRaceViewport short_view = xtr_race_viewport(profiles, heights, 4, 1, false, false);
    const XtrRaceViewport split = xtr_race_viewport(profiles, heights, 3, 2, true, true);
    const XtrRaceViewport wide = xtr_race_viewport(profiles, heights, 6, 1, false, true);
    const XtrRaceViewport fallback = xtr_race_viewport(profiles, heights, 6, 1, false, false);
    const XtrViewportStorage short_bank = xtr_viewport_storage(short_view.width, short_view.height);
    const XtrViewportStorage split_bank = xtr_viewport_storage(split.width, split.height);
    return !short_view.reset_preset && !short_view.double_width && !short_view.double_height &&
        short_view.width == 160 && short_view.height == 64 && short_view.buffer_height == 128 &&
        short_view.horizon == 42 && short_view.quarter_width == 40 && short_view.status_origin == 0 &&
        short_view.left_inset == 64 && short_view.right_inset == 192 &&
        short_view.display_control == 0x400f && short_view.row_modulo == (uint16_t)-40 &&
        short_view.display_left == 129 && short_view.display_right == 193 &&
        short_view.display_top == 82 && short_view.display_bottom == 210 && short_view.strip_bottom == 254 &&
        !split.reset_preset && split.double_width && split.double_height && split.width == 256 &&
        split.height == 100 && split.buffer_height == 100 && split.total_height == 300 &&
        split.display_rows == 150 && split.horizon == 84 && split.quarter_width == 32 &&
        split.left_inset == 80 && split.right_inset == 176 && split.status_origin == 16 &&
        split.display_control == 13 && !split.row_modulo && split.display_top == 42 &&
        split.display_bottom == 342 && split.window_left == 72 && split.window_right == 184 &&
        split.window_bottom == 343 && split.strip_top == 347 && split.strip_bottom == 386 &&
        !wide.reset_preset && wide.preset == 6 && wide.height == 256 && wide.horizon == 192 &&
        fallback.reset_preset && fallback.preset == 4 && fallback.profile.vertical_step == 1 &&
        fallback.height == 128 && fallback.horizon == 84 && fallback.profile.frame_cap == 1 &&
        short_bank.chunky_bytes == 10240 && short_bank.legacy_row_bytes == 40 && short_bank.legacy_bytes == 2560 &&
        split_bank.chunky_bytes == 25600 && split_bank.legacy_row_bytes == 32 && split_bank.legacy_bytes == 3200 &&
        profiles[4].vertical_step == 2;
}

int main(void)
{
    if (!check_viewports()) return EXIT_FAILURE;
    uint8_t release[XTR_RACE_RELEASE_SLOTS];
    if (xtr_race_buffer_release_order(false, release) != 9 || release[0] != XTR_RACE_DISPLAY_SCRATCH ||
        release[1] != XTR_RACE_RASTER_SCRATCH || release[2] != 0 || release[7] != 5 || release[8] != 9 ||
        xtr_race_buffer_release_order(true, release) != 12 || release[9] != 6 || release[11] != 8)
        return EXIT_FAILURE;
    const XtrRaceBufferLayout short_view = xtr_race_buffer_layout(false, false),
                              wide_view = xtr_race_buffer_layout(true, false),
                              chunky_view = xtr_race_buffer_layout(true, true);
    if (short_view.count != 7 || short_view.swap_draw_banks || short_view.allocate[3].slot != 9 ||
        short_view.allocate[4].bytes != 0x5010 || short_view.allocate[4].prefix != 16 ||
        short_view.clear_bytes[5] != 0x5000 || short_view.clear_bytes[9] != 0x2800 ||
        wide_view.count != 10 || wide_view.swap_draw_banks || wide_view.allocate[3].slot != 3 ||
        wide_view.allocate[6].slot != 9 || wide_view.allocate[7].bytes != 0x14010 ||
        !wide_view.allocate[7].fast || wide_view.clear_bytes[0] != 0xa000 ||
        wide_view.clear_bytes[9] != 0x5000 || wide_view.clear_bytes[7] != 0 ||
        !chunky_view.swap_draw_banks || chunky_view.clear_bytes[0] != 0x14000 ||
        chunky_view.clear_bytes[3] != 0x14000 || chunky_view.clear_bytes[9] != 0)
        return EXIT_FAILURE;

    const XtrStartingRoster roster = {
        .home = 2, .visitors = 1, .local = 1, .visiting_view = true, .link_active = true, .arena = true,
    };
    const XtrStartingSeat remote = xtr_starting_seat(roster, 0), local = xtr_starting_seat(roster, 2),
                          computer = xtr_starting_seat(roster, 3);
    if (remote.controller != -1 || remote.local_view || remote.profile != XTR_CAR_PROFILE_ARENA ||
        local.controller != 1 || !local.local_view || local.profile != XTR_CAR_PROFILE_ARENA ||
        computer.controller || computer.local_view || computer.profile != XTR_CAR_PROFILE_INDIVIDUAL ||
        xtr_start_dust_slot(1, roster, 5) != 5 || xtr_start_dust_slot(0, roster, 2) != 2 ||
        xtr_start_dust_slot(0, roster, 3) != -1 || xtr_start_dust_slot(-1, roster, 0) != -1 ||
        xtr_start_dust_slot(-1, roster, 7) != 6 || xtr_start_object(0, 0, false) != XTR_START_OBJECT_KEEP ||
        xtr_start_object(100, 0, false) != XTR_START_OBJECT_VARIANT_1 ||
        xtr_start_object(101, 0, false) != XTR_START_OBJECT_VARIANT_2 ||
        xtr_start_object(1, 0, true) != XTR_START_OBJECT_DISABLE ||
        xtr_start_object(1, -1, false) != XTR_START_OBJECT_DISABLE)
        return EXIT_FAILURE;

    static const uint8_t stick[XTR_START_CONTROL_BYTES] = {3, 2, 1, 0, 4, 8, 1, 2, 16, 32, 64, 0, 2, 1};
    static const uint8_t keys[XTR_START_CONTROL_BYTES] = {2, 0, 0, 1, 0x44, 0x45, 0x20, 0x21, 0x40};
    const XtrStartControls socket = xtr_start_controls(stick, 2);
    const XtrStartControls keyboard = xtr_start_controls(keys, 3);
    uint32_t diagonal[4];
    xtr_start_control_diagonals(socket.axes, diagonal);
    if (socket.keyboard || socket.socket != 2 || socket.selector != 0xffff ||
        socket.initial_mask != 0x00010000 || socket.buttons[1] != 0x00200000 ||
        diagonal[0] != 0x00050000 || diagonal[3] != 0x000a0000 ||
        !keyboard.keyboard || keyboard.initial_mask || keyboard.key_masks[4] != 0x10000000 ||
        xtr_race_mode(1).mode != 1 || xtr_race_mode(4).mode != -1 ||
        xtr_race_mode(2).special || !xtr_race_mode(3).special)
        return EXIT_FAILURE;

    XtrRaceStartInputs input = {.home = 1, .computer = 7, .engine = 1, .wants_demo = true,
                                .allow_race_items = true, .first_power_limit = 5, .second_power_limit = 7};
    XtrRaceStartRules rules = xtr_race_start_rules(input);
    if (rules.local != 1 || rules.total != 8 || !rules.demo || rules.items_locked ||
        rules.first_power_limit != 4 || rules.second_power_limit != 7)
        return EXIT_FAILURE;

    input.special_mode = true;
    input.engine = -1;
    input.home = 2;
    input.visitors = 3;
    input.computer = 2;
    input.visiting_view = true;
    rules = xtr_race_start_rules(input);
    if (rules.local != 3 || rules.total != 7 || rules.demo || !rules.items_locked ||
        rules.first_power_limit != 2 || rules.second_power_limit != 6)
        return EXIT_FAILURE;

    input.engine = 2;
    rules = xtr_race_start_rules(input);
    if (rules.first_power_limit != 5 || rules.second_power_limit != 7 ||
        !check_grid() || xtr_start_route_target(10, 23, 3) != 15 ||
        xtr_start_route_target(0, 0x8000u, 3) != 4096 ||
        xtr_course_surface_limit(0) != 256 || xtr_course_surface_limit(257) != 256 ||
        xtr_course_surface_limit(258) != 0 || xtr_course_surface_limit(3) != 2)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
