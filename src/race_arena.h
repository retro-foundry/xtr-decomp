#ifndef XTR_RACE_ARENA_H
#define XTR_RACE_ARENA_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_ARENA_PROGRESS_LOCKED, XTR_ARENA_PROGRESS_WAIT,
    XTR_ARENA_PROGRESS_PUBLISH, XTR_ARENA_PROGRESS_INVALID,
} XtrArenaProgress;

typedef struct {
    uint32_t first, second, marker_cursor;
    uint16_t stride, offset, marker_word;
    bool extend;
} XtrRaceEdges;

typedef struct {
    uint16_t previous_state;
    bool finished, extend;
} XtrArenaFinish;

XtrArenaProgress xtr_update_arena_progress(XtrEffectMemory memory);
void xtr_assign_race_places(XtrEffectMemory memory);
bool xtr_clear_race_notice_strip(XtrEffectMemory memory, uint16_t player);
bool xtr_update_race_edge_markers(XtrEffectMemory memory, uint16_t marker_word, XtrRaceEdges *edges);
bool xtr_finish_arena(XtrEffectMemory memory, XtrArenaFinish *finish);

#ifdef __cplusplus
}
#endif
#endif
