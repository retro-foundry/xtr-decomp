#include "race_view_pose.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    const XtrDrawPose pose = xtr_draw_pose((XtrViewPose){65535, 99, 700, 9, 15, 65535});
    if (pose.x != 32767 || pose.z != 49 || pose.yaw != 700 || pose.body_direction != 2 ||
        pose.slip != 65535 || pose.lean != 65535) {
        fputs("view pose did not preserve word wrapping and signed lean\n", stderr);
        return EXIT_FAILURE;
    }
    const XtrDrawPose minimum = xtr_draw_pose((XtrViewPose){.steering = 0x8000u});
    if (minimum.lean != 0xfc00u)
        return EXIT_FAILURE;
    static const struct { uint16_t height, drawn; bool tall; } cases[] = {
        {0, 0, false}, {1, 1, false}, {7, 3, false}, {7, 7, true},
        {0x8000u, 0x8000u, false}, {0xffffu, 0xffffu, false},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const XtrDrawPosition p = xtr_draw_position(100, 201, cases[i].height, cases[i].tall);
        if (p.x != 50 || p.z != 100 || p.height != cases[i].drawn)
            return EXIT_FAILURE;
    }
    XtrViewportCursor views = xtr_first_viewport(2, 1, true);
    if (views.slot != (uint16_t)-1 || views.last_slot != (uint16_t)-3 ||
        views.camera_offset != 0xe2 || !xtr_next_viewport(&views) ||
        views.slot != (uint16_t)-2 || views.camera_offset != 2 * 0xe2 ||
        !xtr_next_viewport(&views) || views.slot != (uint16_t)-3 || views.camera_offset != 8 * 0xe2 ||
        xtr_next_viewport(&views) || views.camera_offset != 9 * 0xe2)
        return EXIT_FAILURE;
    views = xtr_first_viewport(1, 0, false);
    if (views.slot != views.last_slot || xtr_next_viewport(&views) ||
        xtr_viewport_dirty_extent(30, 10) != 30 || xtr_viewport_dirty_extent(UINT16_MAX, 10) != 10)
        return EXIT_FAILURE;
    uint8_t source[4 * 16], target[8 * 34];
    for (unsigned i = 0; i < sizeof source; ++i) source[i] = (uint8_t)i;
    for (unsigned i = 0; i < sizeof target; ++i) target[i] = 0xad;
    if (!xtr_copy_indexed_viewport((XtrIndexedViewport){16, 4, 2, 32, 8, 34}, target, source))
        return EXIT_FAILURE;
    for (unsigned row = 0; row < 8; ++row) {
        for (unsigned col = 0; col < 34; ++col) {
            const unsigned source_col = (col & 15u) + (col >= 16u);
            const unsigned index = row < 4 || col >= 32 ? 0xad : row / 2u * 16u + (source_col - (col & 1u));
            if (target[row * 34 + col] != index) return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}
