#include "race_view_pose.h"

XtrDrawPose xtr_draw_pose(XtrViewPose view)
{
    const uint16_t heading = view.body_direction >> 2;
    const uint16_t lean = (uint16_t)((view.steering >> 5) |
                          ((view.steering & 0x8000u) ? 0xf800u : 0));
    return (XtrDrawPose){view.x >> 1, view.z >> 1, view.yaw, heading,
                          (uint16_t)(heading - (view.travel_direction >> 2)), lean};
}

XtrDrawPosition xtr_draw_position(uint16_t x, uint16_t z, uint16_t height, bool tall_view)
{
    if (!tall_view && height > 1 && height < 0x8000u)
        height >>= 1;
    return (XtrDrawPosition){x >> 1, z >> 1, height};
}

XtrViewportCursor xtr_first_viewport(uint16_t local_views, uint16_t first_camera, bool extra_view)
{
    const uint16_t offset = (uint16_t)((uint32_t)first_camera * 0xe2u);
    return (XtrViewportCursor){
        UINT16_MAX, (uint16_t)(0u - local_views - extra_view),
        offset | ((offset & 0x8000u) ? UINT32_C(0xffff0000) : 0), extra_view,
    };
}

bool xtr_next_viewport(XtrViewportCursor *cursor)
{
    cursor->camera_offset += 0xe2;
    --cursor->slot;
    if ((cursor->slot ^ 0x8000u) < (cursor->last_slot ^ 0x8000u))
        return false;
    if (cursor->slot == cursor->last_slot && cursor->extra_view)
        cursor->camera_offset = 8u * 0xe2u;
    return true;
}

uint16_t xtr_viewport_dirty_extent(uint16_t old_rows, uint16_t new_rows)
{
    return (old_rows ^ 0x8000u) < (new_rows ^ 0x8000u) ? new_rows : old_rows;
}

bool xtr_copy_indexed_viewport(XtrIndexedViewport v, uint8_t *target, const uint8_t *source)
{
    const bool expand_x = v.panel_width == 2u * v.columns;
    if (!v.rows || !v.columns || (v.columns & 15) || !v.panel_height ||
        (!expand_x && v.panel_width != v.columns) || v.panel_width > v.pitch ||
        v.dirty_rows > v.rows) return false;

    for (unsigned y = 0; y < v.panel_height; ++y) {
        const unsigned row = (uint32_t)y * v.rows / v.panel_height;
        if (row < (unsigned)(v.rows - v.dirty_rows)) continue;
        const uint8_t *src = source + row * v.columns;
        uint8_t *dst = target + y * v.pitch;
        for (unsigned x = 0; x < v.panel_width; ++x) {
            const unsigned column = x >> expand_x;
            dst[x] = src[(column & ~15u) + 2 * (column & 7u) + ((column >> 3) & 1u)];
        }
    }
    return true;
}
