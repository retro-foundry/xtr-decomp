#ifndef XTR_RACE_CHECKPOINTS_H
#define XTR_RACE_CHECKPOINTS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint16_t x, z; } XtrCoursePoint;
typedef struct {
    XtrCoursePoint reference, anchor, end;
    uint16_t direction;
} XtrCheckpointGate;
typedef struct {
    uint16_t checkpoint;
    bool lap, clear_reverse;
} XtrCheckpointStep;
typedef enum { XTR_LAP_CONTINUES, XTR_OPPONENT_FINISH, XTR_HUMAN_FINISH } XtrLapFinish;
typedef struct { uint16_t lap; XtrLapFinish finish; } XtrLapStep;
typedef struct { uint16_t icon, text, style; } XtrFinishCue;
typedef struct { uint16_t word; uint32_t distance; } XtrCarProgress;

bool xtr_passes_checkpoint(XtrCheckpointGate gate, XtrCoursePoint car, bool backward);
XtrCheckpointStep xtr_next_checkpoint(uint16_t current, uint16_t count, bool reversing);
uint16_t xtr_previous_checkpoint(uint16_t current, uint16_t count);
XtrLapStep xtr_advance_lap(uint16_t lap, uint16_t limit, bool alone, bool human);
XtrFinishCue xtr_finish_cue(uint16_t rank, bool awards_top_three);
XtrCarProgress xtr_car_progress(XtrCoursePoint next_gate, XtrCoursePoint car, uint16_t checkpoint,
                                uint16_t count, uint16_t lap, uint16_t rank, bool finished, bool reversing);
uint16_t xtr_arena_progress(uint16_t score);

#ifdef __cplusplus
}
#endif

#endif
