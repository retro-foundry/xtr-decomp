#ifndef XTR_RACE_STEERING_H
#define XTR_RACE_STEERING_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t rate;
    uint16_t speed;
    uint16_t step;
    uint16_t limit;
    bool human;
} XtrTurn;

typedef struct {
    bool steering;
    bool reversing;
    bool extend;
    bool load_d0;
    bool load_d1;
    bool load_d2_d4;
    uint16_t d0, d1, d2, d4;
} XtrTurnBoundary;

XtrTurnBoundary xtr_apply_turn(XtrTurn *turn, bool left, bool extend);

typedef struct {
    uint32_t heading;
    uint16_t speed;
    uint16_t rate;
    uint16_t centering;
    bool steered;
} XtrHeading;

typedef struct {
    uint16_t rotation;
    uint16_t drag;
} XtrHeadingUpdate;

XtrHeadingUpdate xtr_integrate_heading(XtrHeading *heading);

#ifdef __cplusplus
}
#endif

#endif
