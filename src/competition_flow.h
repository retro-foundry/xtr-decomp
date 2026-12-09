#ifndef XTR_COMPETITION_FLOW_H
#define XTR_COMPETITION_FLOW_H

#include "callback_state.h"
#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned presets, grid_reversals, podium_orders;
} XtrCompetitionTrace;

typedef struct {
    const char *reason;
    uint32_t address;
} XtrCompetitionFault;

/* One competition transition, retaining the shared stack across modal
 * previews, races, garages and result screens. Rendering and input
 * delivery remain with the FrontEnd host. */
XtrCompetitionFault xtr_run_competition(XtrCallbackState *frame, XtrMenuMemory memory,
                                        XtrCompetitionTrace *trace, bool *awaiting_confirm_release);

#ifdef __cplusplus
}
#endif
#endif
