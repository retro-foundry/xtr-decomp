#ifndef XTR_SINGLE_OPPONENTS_H
#define XTR_SINGLE_OPPONENTS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_SCHEDULE_CUPS = 12, XTR_COURSE_NAME_BYTES = 32, XTR_CUP_MAX_ROUNDS = 12 };

typedef struct {
    char title[XTR_COURSE_NAME_BYTES];
} XtrCourseName;

typedef struct {
    uint16_t count;
    XtrCourseName course[XTR_CUP_MAX_ROUNDS];
} XtrCupSchedule;

typedef struct {
    uint16_t cup, round;
    bool from_cup;
} XtrSingleOpponentSet;

XtrSingleOpponentSet xtr_single_opponent_set(const XtrCourseName *chosen,
                                            const XtrCupSchedule cups[XTR_SCHEDULE_CUPS], bool linked);
uint32_t xtr_single_default_variant_offset(uint16_t preset, uint16_t seat);

#ifdef __cplusplus
}
#endif

#endif
