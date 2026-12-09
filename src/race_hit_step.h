#ifndef XTR_RACE_HIT_STEP_H
#define XTR_RACE_HIT_STEP_H

#include "callback_state.h"
#include "race_track_contact.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_HIT_PROP_SCAN = 0x9141ae, XTR_HIT_PROP_RESUME = 0x914228, XTR_HIT_PROP_RESPONSE = 0x914366,
    XTR_HIT_PRIMARY_BEGIN = 0x9145c4, XTR_HIT_PRIMARY_SCAN = 0x9145ce, XTR_HIT_PRIMARY_RESUME = 0x914618,
    XTR_HIT_CONTACT_END = 0x914a16, XTR_HIT_PRIMARY_DEBRIS = 0x914a1e, XTR_HIT_ARENA_FINISH = 0x9134a0,
    XTR_HIT_PEER_CREDIT = 0x913e20, XTR_HIT_SELF_CREDIT = 0x913f36,
};

typedef enum { XTR_HIT_OK, XTR_HIT_INVALID, XTR_HIT_HANDOFF } XtrHitResult;
typedef struct {
    void *context;
    /* True after reaching the continuation. An oracle can stop at the callee. */
    bool (*phase)(void *, XtrCallbackState *, uint32_t entry, uint32_t continuation);
    void (*notice)(void *, XtrCallbackState *, XtrEffectMemory);
} XtrHitHooks;

XtrTrackContactResult xtr_hit_scan_props(XtrCallbackState *frame, XtrEffectMemory memory, unsigned *glances);
bool xtr_hit_prop_response(XtrCallbackState *frame, XtrEffectMemory memory, XtrTrackResponseKind *observed);
bool xtr_hit_scan_primary(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_hit_raise_debris(XtrCallbackState *frame, XtrEffectMemory memory);
XtrHitResult xtr_hit_primary_response(XtrCallbackState *frame, XtrEffectMemory memory, const XtrHitHooks *hooks);
XtrHitResult xtr_hit_airborne_credit(XtrCallbackState *frame, XtrEffectMemory memory, const XtrHitHooks *hooks);
bool xtr_hit_finish_arena(XtrCallbackState *frame, XtrEffectMemory memory, bool *finished);
bool xtr_hit_clear_notice(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_hit_update_edge(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_hit_queue_notice(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
