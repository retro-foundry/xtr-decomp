#ifndef XTR_RACE_THROTTLE_H
#define XTR_RACE_THROTTLE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t speed;
    uint32_t reverse_after;
    uint32_t field;
    uint16_t braking_step;
    uint16_t ai_shift;
    bool human;
    bool boosting;
} XtrThrottle;

typedef struct {
    uint16_t d0;
    bool extend;
    bool d0_is_deadline;
    bool ai_derate;
} XtrThrottleBoundary;

/* Index in the loaded acceleration curve, or -1 when a fixed braking
 * rate or the reverse lockout is in effect. */
int xtr_throttle_curve_index(const XtrThrottle *car, bool accelerate);
XtrThrottleBoundary xtr_throttle_tick(XtrThrottle *car, bool accelerate, bool turning,
                                      uint16_t curve_step, bool extend);

#ifdef __cplusplus
}
#endif

#endif
