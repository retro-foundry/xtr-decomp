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
    return EXIT_SUCCESS;
}
