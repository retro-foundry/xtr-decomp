#ifndef XTR_LAUNCH_INPUT_H
#define XTR_LAUNCH_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t mode;
    uint16_t latch;
    uint16_t timer;
} XtrLaunchInput;

typedef enum {
    XTR_LAUNCH_RELEASED,
    XTR_LAUNCH_HELD,
    XTR_LAUNCH_OUTSIDE_COUNTDOWN,
    XTR_LAUNCH_TOO_EARLY,
    XTR_LAUNCH_BOOST
} XtrLaunchEdge;

XtrLaunchEdge xtr_launch_input(XtrLaunchInput *input, bool accelerator, int16_t countdown, int16_t ticks);
bool xtr_launch_boost_tick(XtrLaunchInput *input);

#ifdef __cplusplus
}
#endif

#endif
