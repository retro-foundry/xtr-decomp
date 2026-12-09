#ifndef XTR_RACE_DISPATCH_H
#define XTR_RACE_DISPATCH_H

#include "race_drivers.h"
#include "race_effect_tick.h"
#include "race_hit_step.h"
#include "race_progress.h"
#include "race_render_live.h"
#include "race_vehicle_contact.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    XtrVehicleContactStats vehicle;
    unsigned props[XTR_TRACK_RESPONSE_COUNT], glances, underside_crashes;
} XtrRaceContactTrace;

typedef struct {
    void *context;
    XtrCallbackState *frame;
    XtrEffectMemory (*effects)(void *);
    XtrEffectMemory (*render_memory)(void *);
    void (*call)(void *, uint32_t entry);
    XtrHitHooks hit;
    void (*record_export)(void *, unsigned deferred);
    const uint16_t *ports;
    const bool *awaiting_release;
    uint32_t *palette;
    XtrRaceRenderer *renderer;
    XtrRaceContactTrace *contacts;
    XtrRaceDriverStats *drivers;
    XtrRaceProgressStats *progress;
    bool trace_renderer;
} XtrRaceDispatch;

typedef enum {
    XTR_RACE_NOT_HANDLED, XTR_RACE_CONTINUE, XTR_RACE_POP_PACKED, XTR_RACE_POP_ALIGNED,
} XtrRaceContinuation;

typedef struct {
    XtrRaceContinuation next;
    XtrEffectFault fault;
} XtrRaceDispatchResult;

/* The host applies the indicated stack return. Routines which update PC
 * themselves return CONTINUE, including call/resume pairs inside a field. */
XtrRaceDispatchResult xtr_race_dispatch(const XtrRaceDispatch *race);
void xtr_race_draw_effect_slot(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
