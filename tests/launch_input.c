#include "launch_input.h"

#include <stdio.h>

int main(void)
{
    XtrLaunchInput input = {0};
    if (xtr_launch_input(&input, true, 1, 12) != XTR_LAUNCH_TOO_EARLY ||
        input.mode || input.latch != 1 || input.timer)
        return fputs("an early press must latch without a boost\n", stderr), 1;
    if (xtr_launch_input(&input, true, 1, 6) != XTR_LAUNCH_HELD || input.mode || input.timer)
        return fputs("holding Up cannot generate a new edge\n", stderr), 1;
    if (xtr_launch_input(&input, false, 1, 5) != XTR_LAUNCH_RELEASED || input.latch)
        return fputs("release must rearm the latch\n", stderr), 1;
    if (xtr_launch_input(&input, true, 1, 4) != XTR_LAUNCH_BOOST ||
        input.mode != 10 || input.latch != 1 || input.timer != 220)
        return fputs("a timed press starts the original boost\n", stderr), 1;
    if (xtr_launch_input(&input, false, 1, 2) != XTR_LAUNCH_RELEASED ||
        input.mode || input.latch || input.timer != 220)
        return fputs("release clears mode and latch, not the timer word\n", stderr), 1;
    if (xtr_launch_input(&input, true, 0, 0) != XTR_LAUNCH_OUTSIDE_COUNTDOWN || input.mode)
        return fputs("green does not award the countdown boost\n", stderr), 1;
    input = (XtrLaunchInput){0};
    if (xtr_launch_input(&input, true, 1, 6) != XTR_LAUNCH_BOOST)
        return fputs("the six-tick boundary is inclusive\n", stderr), 1;
    for (unsigned tick = 220; tick > 0; --tick)
        if (!xtr_launch_boost_tick(&input) || input.timer != tick - 1 || input.mode != 10)
            return fputs("boost must stay active through tick zero\n", stderr), 1;
    if (xtr_launch_boost_tick(&input) || input.timer != UINT16_MAX || input.mode != 0 || input.latch != 1)
        return fputs("boost expires at minus one without changing the latch\n", stderr), 1;
    return 0;
}
