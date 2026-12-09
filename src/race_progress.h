#ifndef XTR_RACE_PROGRESS_H
#define XTR_RACE_PROGRESS_H

#include "callback_state.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned standings, forward_gates, backward_gates, laps, human_finishes;
    unsigned rollouts, primary_results, alternate_results;
} XtrRaceProgressStats;

typedef struct {
    XtrEffectMemory memory;
    XtrCallbackState *frame;
    void (*notice_call)(void *context, uint32_t original_entry);
    XtrRaceProgressStats *trace;
} XtrRaceProgress;

typedef enum {
    XTR_PROGRESS_WAIT, XTR_PROGRESS_PUBLISHED, XTR_PROGRESS_BAD_ARENA,
} XtrRaceProgressResult;

XtrRaceProgressResult xtr_race_progress_update(const XtrRaceProgress *race);
void xtr_race_progress_standings(const XtrRaceProgress *race, bool allow_solo_shortcut);
void xtr_race_progress_results(const XtrRaceProgress *race);

#ifdef __cplusplus
}
#endif
#endif
