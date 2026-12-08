#include "launch_input.h"

/* Original per-car launch input, $91c942–$91c97e. The loop around this
 * routine and the subsequent boost simulation are independent of the latch. */
XtrLaunchEdge xtr_launch_input(XtrLaunchInput *input, bool accelerator, int16_t countdown, int16_t ticks)
{
    if (!accelerator) {
        input->mode = 0;
        input->latch = 0;
        return XTR_LAUNCH_RELEASED;
    }
    if (input->latch != 0)
        return XTR_LAUNCH_HELD;
    input->latch = 1;
    if (countdown != 1)
        return XTR_LAUNCH_OUTSIDE_COUNTDOWN;
    if (ticks > 6)
        return XTR_LAUNCH_TOO_EARLY;
    input->mode = 10;
    input->timer = 220;
    return XTR_LAUNCH_BOOST;
}

/* The zero tick still uses boost mode. It expires at the first negative tick. */
bool xtr_launch_boost_tick(XtrLaunchInput *input)
{
    if (!(--input->timer & 0x8000u))
        return true;
    input->mode = 0;
    return false;
}
