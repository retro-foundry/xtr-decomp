#ifndef XTR_RACE_SETUP_H
#define XTR_RACE_SETUP_H

#include <stdbool.h>
#include <stdint.h>

#include "race_effects.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t home, visitors, computer;
    uint16_t first_power_limit, second_power_limit;
    int16_t race_mode, engine;
    bool special_mode, visiting_view, wants_demo, allow_race_items;
} XtrRaceStartInputs;

typedef struct {
    uint16_t local, total, first_power_limit, second_power_limit;
    bool demo, items_locked;
} XtrRaceStartRules;

typedef struct {
    uint32_t x, z;
    uint16_t heading;
} XtrStartPose;

typedef struct {
    XtrStartPose next;
    uint32_t alternating_offset, view_x, view_z;
} XtrStartGrid;

typedef struct {
    XtrStartPose position;
    uint32_t camera_x, camera_z, fixed_heading;
    uint16_t cell_x, cell_z, camera_cell_x, camera_cell_z;
} XtrGridPlacement;

enum { XTR_START_CONTROL_BYTES = 14, XTR_START_CONTROLLERS = 4 };

typedef struct {
    int16_t mode;
    bool special;
} XtrRaceMode;

void xtr_seed_race_defaults(XtrEffectMemory memory);
void xtr_bind_race_sprite_banks(XtrEffectMemory memory);
bool xtr_select_race_memory_profile(XtrEffectMemory memory, uint32_t largest_fast_block);

typedef struct {
    uint32_t initial_mask;
    bool keyboard;
    uint8_t socket;
    uint16_t selector;
    uint32_t axes[4], buttons[6], key_masks[5];
} XtrStartControls;

typedef struct {
    unsigned home, visitors, local;
    bool visiting_view, link_active, arena, shared_human_profile;
} XtrStartingRoster;

typedef enum {
    XTR_CAR_PROFILE_INDIVIDUAL, XTR_CAR_PROFILE_SHARED, XTR_CAR_PROFILE_ARENA
} XtrStartCarProfile;

typedef struct {
    int16_t controller;
    bool local_view;
    XtrStartCarProfile profile;
} XtrStartingSeat;

typedef enum {
    XTR_START_OBJECT_KEEP, XTR_START_OBJECT_DISABLE, XTR_START_OBJECT_VARIANT_1, XTR_START_OBJECT_VARIANT_2
} XtrStartObject;

enum { XTR_VIEW_PROFILES = 8, XTR_VIEW_LAYOUTS = 4, XTR_SHORT_VIEW_FALLBACK = 4 };

typedef struct {
    uint16_t horizon, camera_height, width, panorama, horizontal_step, vertical_step, frame_cap;
} XtrViewProfile;

typedef struct {
    XtrViewProfile profile;
    unsigned preset;
    bool reset_preset, double_width, double_height;
    uint16_t width, height, buffer_height, total_height, horizon, quarter_width, display_rows;
    uint16_t left_inset, right_inset, status_origin, display_control, row_modulo;
    uint16_t display_left, display_right, window_left, window_right;
    uint16_t display_top, display_bottom, window_bottom, strip_top, strip_bottom;
} XtrRaceViewport;

XtrRaceViewport xtr_race_viewport(const XtrViewProfile profiles[XTR_VIEW_PROFILES],
                                 const uint16_t heights[XTR_VIEW_PROFILES],
                                 unsigned preset, uint16_t local_players, bool extra_view, bool wide);

typedef struct {
    uint32_t chunky_bytes, legacy_bytes;
    uint16_t legacy_row_bytes;
} XtrViewportStorage;

XtrViewportStorage xtr_viewport_storage(uint16_t width, uint16_t height);

enum {
    XTR_RACE_BUFFER_SLOTS = 10, XTR_RACE_DISPLAY_SCRATCH = 10, XTR_RACE_RASTER_SCRATCH = 11,
    XTR_RACE_RELEASE_SLOTS = 12,
};

typedef struct {
    uint32_t bytes;
    uint8_t slot, prefix;
    bool fast;
} XtrRaceBufferRequest;

typedef struct {
    XtrRaceBufferRequest allocate[XTR_RACE_BUFFER_SLOTS];
    uint32_t clear_bytes[XTR_RACE_BUFFER_SLOTS];
    unsigned count;
    bool swap_draw_banks;
} XtrRaceBufferLayout;

XtrRaceBufferLayout xtr_race_buffer_layout(bool wide, bool chunky_active);
unsigned xtr_race_buffer_release_order(bool wide, uint8_t slots[XTR_RACE_RELEASE_SLOTS]);
XtrStartingSeat xtr_starting_seat(XtrStartingRoster roster, unsigned slot);
XtrStartObject xtr_start_object(int16_t kind, int16_t race_mode, bool special_mode);
int xtr_start_dust_slot(int16_t mode, XtrStartingRoster roster, unsigned slot);
XtrRaceMode xtr_race_mode(uint16_t menu_mode);
XtrStartControls xtr_start_controls(const uint8_t raw[XTR_START_CONTROL_BYTES], unsigned slot);
void xtr_start_control_diagonals(const uint32_t axes[4], uint32_t diagonals[4]);
XtrRaceStartRules xtr_race_start_rules(XtrRaceStartInputs inputs);
uint16_t xtr_course_surface_limit(uint16_t source);
XtrStartGrid xtr_start_grid(XtrStartPose origin);
XtrGridPlacement xtr_start_pose(XtrStartPose position);
XtrGridPlacement xtr_next_grid_place(XtrStartGrid *grid);
uint16_t xtr_start_route_target(uint16_t previous, uint16_t next, uint16_t factor);

#ifdef __cplusplus
}
#endif

#endif
