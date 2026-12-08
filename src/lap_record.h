#ifndef XTR_LAP_RECORD_H
#define XTR_LAP_RECORD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_LAP_UNTIMED,
    XTR_LAP_NO_RECORD,
    XTR_LAP_PERSONAL_BEST,
    XTR_LAP_RACE_BEST
} XtrLapDecision;

typedef struct {
    XtrLapDecision decision;
    uint16_t recorded_ticks;
} XtrLapRecord;

bool xtr_lap_is_faster(uint16_t candidate, uint16_t existing);
XtrLapRecord xtr_lap_record(uint16_t elapsed, uint16_t personal_best,
                            uint16_t race_best, bool player_controlled);

#ifdef __cplusplus
}
#endif

#endif
