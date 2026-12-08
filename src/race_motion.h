#ifndef XTR_RACE_MOTION_H
#define XTR_RACE_MOTION_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint32_t x, z; } XtrRacePosition;
typedef struct { uint16_t sine, cosine; } XtrRaceDirection;

typedef struct {
    XtrRacePosition position;
    XtrRacePosition vector;
    uint16_t residual;
    uint16_t last_step;
    bool z_carry;
} XtrRaceMotion;

/* The residual vector is applied after forward motion and before collision. */
XtrRaceMotion xtr_race_motion(XtrRacePosition origin,
                              XtrRaceDirection travel, XtrRaceDirection recoil,
                              uint16_t speed, uint16_t residual);
/* A retry within the same tick keeps its new rebound magnitude. */
XtrRaceMotion xtr_race_retry_motion(XtrRacePosition origin,
                                    XtrRaceDirection travel, XtrRaceDirection recoil,
                                    uint16_t speed, uint16_t residual);
XtrRaceMotion xtr_race_rear_point(XtrRacePosition origin, XtrRaceDirection body);

#ifdef __cplusplus
}
#endif

#endif
