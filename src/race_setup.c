#include "race_setup.h"

#include <string.h>

static uint8_t *at(XtrEffectMemory m, uint32_t address, uint32_t bytes)
{
    return m.memory(m.context, address, bytes);
}

static void set_word(XtrEffectMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = at(m, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(XtrEffectMemory m, uint32_t address, uint32_t value)
{
    set_word(m, address, (uint16_t)(value >> 16));
    set_word(m, address + 2, (uint16_t)value);
}

static void copy_bytes(XtrEffectMemory m, uint32_t to, uint32_t from, uint32_t count)
{
    memcpy(at(m, to, count), at(m, from, count), count);
}

void xtr_seed_race_defaults(XtrEffectMemory m)
{
    enum {
        STEERING_SOCKET = 0x912c2e, SECOND_SOCKET = 0x912c30, LINK_VIEW = 0x8e1416,
        FIRST_VISITOR = 0x8e1418, LINK_CURSOR = 0x8e141a, LINK_ENABLED = 0x8e1414,
        START_FLAGS = 0x8e1420, PAUSE_LAST_ROW = 0x90cee4, PAUSE_GAP_ROW = 0x90cee2,
        DEMO_ENABLED = 0x8e1410, MODE = 0x8e1540, SPECIAL_MODE = 0x8e1542,
        DUST_MODE = 0x8dfa70, ASSISTS = 0x90fb20, ARENA_SCORE_TO_WIN = 0x90fa18,
        ITEMS_DISABLED = 0x90d72e, LAP_LIMIT = 0x8e1522, RECORD_TICKS = 0x8e1520,
        LAP_DISPLAY = 0x8e143c, PLAYER_RECORD = 0x8e14d2,
        CONTROL_CONFIG = 0x912c2a, CAR_TUNING = 0x8e157a, CAR_PROFILE = 0x2c,
        CAR_FIRST = 0x8e16da, CAR_BYTES = 0xe2, DRIVERS = 8,
    };
    static const struct { uint32_t address; uint16_t value; } words[] = {
        {STEERING_SOCKET, UINT16_MAX}, {SECOND_SOCKET, UINT16_MAX}, {LINK_VIEW, 0},
        {FIRST_VISITOR, 1}, {LINK_CURSOR, 0}, {LINK_ENABLED, 0}, {START_FLAGS, 0},
        {PAUSE_LAST_ROW, 4}, {PAUSE_GAP_ROW, 2}, {DEMO_ENABLED, 0}, {MODE, 1},
        {SPECIAL_MODE, 0}, {DUST_MODE, 0}, {ASSISTS, 0}, {ASSISTS + 2, 0},
        {0x8e1412, 0}, {ITEMS_DISABLED, 0}, {LAP_LIMIT, 5},
        {ARENA_SCORE_TO_WIN, 1}, {RECORD_TICKS, 6000}, {LAP_DISPLAY, 1}, {PLAYER_RECORD, UINT16_MAX},
    };
    for (unsigned i = 0; i < sizeof words / sizeof words[0]; ++i)
        set_word(m, words[i].address, words[i].value);
    copy_bytes(m, 0x8e140e, 0, 2);
    set_long(m, CONTROL_CONFIG, 0);
    copy_bytes(m, 0x8dfa68, 0x8df35c, 8); // Saved profile selection for each viewport layout.
    copy_bytes(m, 0x8df6e8, 0x8df364, 0x380);
    copy_bytes(m, 0x8e1eda, 0x8e1eea, 16); // Initial grid order.

    for (uint16_t i = 0; i < DRIVERS; ++i) {
        const uint32_t car = CAR_FIRST + (uint32_t)i * CAR_BYTES;
        const uint32_t tuning = CAR_TUNING + (uint32_t)i * CAR_PROFILE;
        set_word(m, car + 0x30, i);
        set_word(m, car + 0x32, i);
        set_long(m, car + 0xa6, 0);
        copy_bytes(m, car + 0x40, tuning + 0x18, 2);
        copy_bytes(m, car + 0x38, tuning + 0x1a, 4);
        copy_bytes(m, car + 0x42, tuning + 0x1e, 4);
        copy_bytes(m, car + 0x4c, tuning + 0x22, 6);
        copy_bytes(m, car + 0xc6, tuning + 0x28, 2);
    }
}

void xtr_bind_race_sprite_banks(XtrEffectMemory m)
{
    static const uint32_t drivers[] = {
        0x8e641c, 0x8e87d6, 0x8eab8e, 0x8ed1cc, 0x8efed4, 0x8f1f1e, 0x8f4586, 0x8f724a,
    };
    for (unsigned i = 0; i < sizeof drivers / sizeof drivers[0]; ++i)
        set_long(m, 0x8e158e + 0x2cu * i, drivers[i]);
    set_long(m, 0x8e1546, 0x8f9b6a);
    set_long(m, 0x8e154a, 0x8fb192);
    for (unsigned i = 0; i < 24; ++i)
        set_long(m, 0x900f34 + 4u * i, 0x900f94 + 0x82u * i);
    set_long(m, 0x905370, 0x9047f2);
    set_long(m, 0x905394, 0x904da4);
}

bool xtr_select_race_memory_profile(XtrEffectMemory m, uint32_t largest_fast_block)
{
    const bool wide = !(largest_fast_block & UINT32_C(0x80000000)) && largest_fast_block >= 0x2ee00u;
    set_word(m, 0x8e144c, wide ? 1 : 0);
    set_word(m, 0x8e143e, wide ? UINT16_MAX : 0);
    return wide;
}

static int32_t signed_word(uint16_t value)
{
    return value < 0x8000u ? (int32_t)value : (int32_t)value - 65536;
}

XtrRaceViewport xtr_race_viewport(const XtrViewProfile profiles[XTR_VIEW_PROFILES],
                                 const uint16_t heights[XTR_VIEW_PROFILES],
                                 unsigned preset, uint16_t local_players, bool extra_view, bool wide)
{
    /* $919f50: the 64-row bank cannot represent the two taller doubled
     * presets. Reset the selected profile and use the authored 64-row one. */
    XtrRaceViewport v = {0};
    v.reset_preset = !wide && profiles[preset].vertical_step != 2 && signed_word(heights[preset]) > 64;
    v.preset = v.reset_preset ? XTR_SHORT_VIEW_FALLBACK : preset;
    v.profile = profiles[v.preset];
    if (v.reset_preset)
        v.profile.vertical_step = 1;
    v.double_width = v.profile.horizontal_step != 2;
    v.double_height = v.profile.vertical_step != 2;
    v.height = (uint16_t)(heights[v.preset] << v.double_height);
    v.horizon = (uint16_t)(v.profile.horizon << v.double_height);
    v.buffer_height = (uint16_t)(v.height << !v.double_height);
    v.total_height = (uint16_t)((uint32_t)v.height * (local_players + extra_view));
    v.display_rows = v.total_height >> v.double_height;

    /* $91a084: status offsets use the half-width even with a wide profile.
     * Preserve the word truncation before the shifts and byte stores. */
    const uint16_t width = signed_word(v.profile.width) > 160 ? v.profile.width >> 1 : v.profile.width;
    v.width = (uint16_t)(width << v.double_width);
    v.quarter_width = width >> 2;
    const uint16_t side = (uint16_t)(((uint16_t)(width - 96) >> 5) << 4);
    v.left_inset = (uint16_t)(96 - side);
    v.right_inset = (uint16_t)(160 + side);
    v.status_origin = (uint16_t)(v.left_inset - 64);

    /* $91a0d8: the still-translated display handlers read these geometry
     * fields. Preparing them here needs no Amiga register writes. */
    v.display_control = width == 128 ? 13 : 15;
    if (!v.double_height) {
        v.row_modulo = (uint16_t)(0u - v.quarter_width);
        v.display_control |= 0x4000;
    }
    const uint16_t spacing = (uint16_t)((uint16_t)(160 - width) & 0xffe0u);
    v.display_left = (uint16_t)(0x81 + spacing);
    v.display_right = (uint16_t)(0xc1 - spacing);
    v.window_left = (uint16_t)(0x38 + (spacing >> 1));
    v.window_right = (uint16_t)(0xa0 - (spacing >> 1));
    if ((uint8_t)v.window_right == 0x90)
        v.window_right = 0xb8;

    const uint16_t top_rows = signed_word(v.display_rows) > 104 ? 104 : v.display_rows;
    v.display_top = (uint16_t)(42 + 104 - top_rows);
    v.display_bottom = (uint16_t)(v.display_top + 2u * v.display_rows);
    v.window_bottom = (uint16_t)(v.display_bottom + 1);
    v.strip_top = (uint16_t)(v.window_bottom + 4);
    v.strip_bottom = (uint16_t)(v.strip_top + 39);
    return v;
}

XtrViewportStorage xtr_viewport_storage(uint16_t width, uint16_t height)
{
    /* $91a870: the original display callback uses half-width view
     * coordinates but steps to the next view by whole scanlines. */
    const uint16_t legacy_width = signed_word(width) <= 160 ? (uint16_t)(width << 1) : width;
    const uint16_t row_bytes = legacy_width >> 3;
    return (XtrViewportStorage){
        .chunky_bytes = (uint32_t)width * height,
        .legacy_bytes = (uint32_t)row_bytes * height,
        .legacy_row_bytes = row_bytes,
    };
}

XtrRaceMode xtr_race_mode(uint16_t menu_mode)
{
    /* $918c9a: modes 1, 2 and 4 select the standard Race rules.
     * The other menu mode uses the normal race with its extra flag. */
    switch (menu_mode) {
    case 1: return (XtrRaceMode){1, false};
    case 2: return (XtrRaceMode){0, false};
    case 4: return (XtrRaceMode){-1, false};
    default: return (XtrRaceMode){0, true};
    }
}

XtrStartControls xtr_start_controls(const uint8_t raw[XTR_START_CONTROL_BYTES], unsigned slot)
{
    /* $918ed2: one byte lane per player in the shared device word.
     * Device 2 supplies five raw keys. Devices 0, 1, 3 and 4 use the
     * four socket tables, with 3 and 4 sharing a selector. */
    XtrStartControls control = {0};
    if (slot >= XTR_START_CONTROLLERS)
        return control;
    const unsigned lane = slot * 8u;
    control.initial_mask = raw[2] ? UINT32_C(1) << lane : 0;
    if (raw[0] == 2) {
        control.keyboard = true;
        for (unsigned key = 0; key < 5; ++key)
            control.key_masks[key] = UINT32_C(1) << (key + lane);
    } else {
        control.socket = raw[0] < 2 ? raw[0] : raw[0] == 3 ? 2 : 3;
        const int32_t selector = raw[1] < 128 ? raw[1] : (int32_t)raw[1] - 256;
        control.selector = control.socket < 2 ? (uint16_t)(selector - 1) : UINT16_MAX;
        static const unsigned axis_bytes[] = {6, 7, 4, 5};
        for (unsigned axis = 0; axis < 4; ++axis)
            control.axes[axis] = (uint32_t)raw[axis_bytes[axis]] << lane;
        for (unsigned button = 0; button < 6; ++button)
            control.buttons[button] = (uint32_t)raw[8 + button] << lane;
    }
    return control;
}

void xtr_start_control_diagonals(const uint32_t axes[4], uint32_t diagonals[4])
{
    diagonals[0] = axes[0] | axes[2];
    diagonals[1] = axes[1] | axes[2];
    diagonals[2] = axes[0] | axes[3];
    diagonals[3] = axes[1] | axes[3];
}

XtrStartingSeat xtr_starting_seat(XtrStartingRoster r, unsigned slot)
{
    /* $919ace: human entries come first. A linked race marks the remote
     * group negative, without changing its previously selected profile. */
    const bool human = slot < r.home + r.visitors;
    const unsigned remote_first = r.visiting_view ? 0 : r.home;
    const unsigned local_first = r.visiting_view ? r.home : 0;
    return (XtrStartingSeat){
        .controller = !human ? 0 :
            r.link_active && slot >= remote_first && slot - remote_first < r.visitors ? -1 : 1,
        .local_view = slot >= local_first && slot - local_first < r.local,
        .profile = !human ? XTR_CAR_PROFILE_INDIVIDUAL :
            r.arena ? XTR_CAR_PROFILE_ARENA :
            r.shared_human_profile ? XTR_CAR_PROFILE_SHARED : XTR_CAR_PROFILE_INDIVIDUAL,
    };
}

XtrStartObject xtr_start_object(int16_t kind, int16_t race_mode, bool special_mode)
{
    /* $919cb8: a positive object kind denotes a race pickup. The normal
     * mode assigns one of two authored models. Other modes remove it. */
    if (kind <= 0)
        return XTR_START_OBJECT_KEEP;
    if (race_mode || special_mode)
        return XTR_START_OBJECT_DISABLE;
    return kind > 100 ? XTR_START_OBJECT_VARIANT_2 : XTR_START_OBJECT_VARIANT_1;
}

int xtr_start_dust_slot(int16_t mode, XtrStartingRoster r, unsigned slot)
{
    if (mode > 0)
        return (int)slot;
    if (!mode)
        return xtr_starting_seat(r, slot).local_view ? (int)slot : -1;
    /* $919f40 clears the first pointer, then the original DBRA enters
     * the ordinary assignment loop with the buffer cursor unchanged. */
    return (int)slot - 1;
}

XtrRaceBufferLayout xtr_race_buffer_layout(bool wide, bool chunky_active)
{
    /* $91a278/$91a592: three presentation banks, three drawing banks
     * with 16 bytes of metadata, and a scratch bank. The wide profile
     * also owns three fast drawing banks. Allocation order is important
     * because the translated callbacks share the original registry. */
    XtrRaceBufferLayout layout = {0};
    for (unsigned i = 0; i < 3; ++i) {
        layout.allocate[layout.count++] = (XtrRaceBufferRequest){wide ? 0x14000u : 0x5000u, (uint8_t)i, 0, false};
        layout.clear_bytes[i] = !wide ? 0x5000 : chunky_active ? 0x14000 : 0xa000;
    }
    if (!wide)
        layout.allocate[layout.count++] = (XtrRaceBufferRequest){0x2800, 9, 0, false};
    for (unsigned i = 3; i < 6; ++i) {
        layout.allocate[layout.count++] = (XtrRaceBufferRequest){wide ? 0xa010u : 0x5010u, (uint8_t)i, 16, false};
        layout.clear_bytes[i] = layout.clear_bytes[0];
    }
    if (wide) {
        layout.allocate[layout.count++] = (XtrRaceBufferRequest){0x5000, 9, 0, false};
        for (unsigned i = 6; i < 9; ++i)
            layout.allocate[layout.count++] = (XtrRaceBufferRequest){0x14010, (uint8_t)i, 16, true};
    }
    layout.clear_bytes[9] = !wide ? 0x2800 : chunky_active ? 0 : 0x5000;
    layout.swap_draw_banks = wide && chunky_active;
    return layout;
}

unsigned xtr_race_buffer_release_order(bool wide, uint8_t slots[XTR_RACE_RELEASE_SLOTS])
{
    /* $91aba2: scratch, three present banks, active draw banks, row
     * scratch, then the three spare draw banks only in the wide profile. */
    static const uint8_t order[] = {XTR_RACE_DISPLAY_SCRATCH, XTR_RACE_RASTER_SCRATCH,
                                   0, 1, 2, 3, 4, 5, 9, 6, 7, 8};
    const unsigned count = wide ? XTR_RACE_RELEASE_SLOTS : XTR_RACE_RELEASE_SLOTS - 3;
    for (unsigned i = 0; i < count; ++i)
        slots[i] = order[i];
    return count;
}

XtrRaceStartRules xtr_race_start_rules(XtrRaceStartInputs i)
{
    /* $91934c: the starting field sets the two AI power thresholds.
     * Some modes deliberately retain one or both authored thresholds. */
    XtrRaceStartRules rules = {
        .local = i.visiting_view ? i.visitors : i.home,
        .total = (uint16_t)(i.home + i.visitors + i.computer),
        .first_power_limit = i.first_power_limit,
        .second_power_limit = i.second_power_limit,
        .items_locked = !i.allow_race_items || i.engine < 0,
    };
    rules.demo = i.wants_demo && rules.local <= 2;
    if ((!i.special_mode && !i.race_mode) || !i.engine) {
        const uint16_t front = rules.total - (rules.total >> 1);
        rules.first_power_limit = front < 3 ? 3 : front;
    } else if (i.engine < 0) {
        const uint16_t rear = rules.total - (rules.total >> 2);
        rules.first_power_limit = 2;
        rules.second_power_limit = rear < 3 ? 3 : rear;
    }
    return rules;
}

uint16_t xtr_course_surface_limit(uint16_t source)
{
    /* $919548 keeps the source as the upper threshold, using this
     * separately normalized predecessor when a car enters a surface. */
    const int32_t limit = signed_word((uint16_t)(source - 1u));
    return limit <= 0 ? 0x100u : limit > 0x100 ? 0u : (uint16_t)limit;
}

XtrStartGrid xtr_start_grid(XtrStartPose origin)
{
    /* $91974c: offsets are 16.16 world coordinates. The camera leads the
     * car by 166 units and the regular grid advances 128 units per car. */
    XtrStartGrid grid = {.next = origin};
    switch (origin.heading) {
    case 0:
        grid.alternating_offset = 0xff800000u;
        grid.view_z = 0x00a60000u;
        break;
    case 180:
        grid.alternating_offset = 0xff800000u;
        grid.view_x = 0xff5a0000u;
        break;
    case 360:
        grid.alternating_offset = 0x00800000u;
        grid.view_z = 0xff5a0000u;
        break;
    default:
        grid.alternating_offset = 0x00800000u;
        grid.view_x = 0x00a60000u;
        break;
    }
    return grid;
}

static XtrGridPlacement start_placement(XtrStartPose position, uint32_t view_x, uint32_t view_z)
{
    const uint32_t camera_x = position.x + view_x, camera_z = position.z + view_z;
    return (XtrGridPlacement){
        .position = position,
        .camera_x = camera_x, .camera_z = camera_z,
        .fixed_heading = (uint32_t)(uint16_t)(position.heading << 2) << 8,
        .cell_x = (uint16_t)(position.x >> 17), .cell_z = (uint16_t)(position.z >> 17),
        .camera_cell_x = (uint16_t)(camera_x >> 17), .camera_cell_z = (uint16_t)(camera_z >> 17),
    };
}

XtrGridPlacement xtr_start_pose(XtrStartPose position)
{
    /* The arena replaces the grid position and heading with an authored
     * start for each car, then applies the same camera offset. */
    const XtrStartGrid grid = xtr_start_grid(position);
    return start_placement(position, grid.view_x, grid.view_z);
}

XtrGridPlacement xtr_next_grid_place(XtrStartGrid *grid)
{
    const XtrGridPlacement placement = start_placement(grid->next, grid->view_x, grid->view_z);
    const uint32_t spacing = 0x00800000u;
    switch (grid->next.heading) {
    case 0:
        grid->next.x += grid->alternating_offset;
        grid->next.z += spacing;
        break;
    case 180:
        grid->next.x -= spacing;
        grid->next.z += grid->alternating_offset;
        break;
    case 360:
        grid->next.x += grid->alternating_offset;
        grid->next.z -= spacing;
        break;
    default:
        grid->next.x += spacing;
        grid->next.z += grid->alternating_offset;
        break;
    }
    grid->alternating_offset = 0u - grid->alternating_offset;
    return placement;
}

uint16_t xtr_start_route_target(uint16_t previous, uint16_t next, uint16_t factor)
{
    /* $919944: MULS produces a long, but the following ASR shifts
     * only its low word. Keep the truncation before the signed shift. */
    const uint16_t product = (uint16_t)(signed_word((uint16_t)(previous - next)) * signed_word(factor));
    const int32_t truncated = signed_word(product);
    const int32_t scaled = truncated >= 0 ? truncated / 8 : (truncated - 7) / 8;
    return (uint16_t)(previous - scaled);
}
