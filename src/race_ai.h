#ifndef XTR_RACE_AI_H
#define XTR_RACE_AI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Word reads relative to the original atan table base. */
typedef uint16_t (*XtrAiReadAngle)(void *context, int32_t offset);

typedef struct {
    uint16_t controls;
    uint16_t steering;
    uint16_t reverse_ticks;
    bool set_steering;
    bool set_reverse_ticks;
} XtrAiDrive;

/* Race's authored atan table gives a bearing from signed word deltas. */
uint16_t xtr_bearing_from_delta(int32_t dx, int32_t dz, XtrAiReadAngle read, void *context);
typedef struct {
    int32_t offset;
    uint32_t scaled_sample;
    uint16_t shift, quadrant, leading_zeros;
    bool add_angle;
} XtrBearingLookup;
uint16_t xtr_bearing_with_lookup(int32_t dx, int32_t dz, XtrAiReadAngle read,
                                 void *context, XtrBearingLookup *lookup);

/* Coordinates are the high words of the car position and the route target
 * in half-grid units. Headings use 720 steps per revolution. */
uint16_t xtr_ai_bearing(uint16_t car_x, uint16_t car_z, uint16_t target_x,
                        uint16_t target_z, XtrAiReadAngle read, void *context);
XtrAiDrive xtr_ai_drive(uint16_t target, uint16_t steering_heading,
                        uint16_t speed, uint16_t steering_cap,
                        uint16_t reverse_ticks, uint16_t controls);

#ifdef __cplusplus
}
#endif

#endif
