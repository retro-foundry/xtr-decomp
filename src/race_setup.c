#include "race_setup.h"

static int32_t signed_word(uint16_t value)
{
    return value < 0x8000u ? (int32_t)value : (int32_t)value - 65536;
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
