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
