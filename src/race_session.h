#ifndef XTR_RACE_SESSION_H
#define XTR_RACE_SESSION_H

#include "race_display_config.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RACE_SESSION_BEGIN = 0x91cb78, XTR_RACE_SESSION_END = 0x91cbfe,
    XTR_RACE_DEFAULTS = 0x91af10, XTR_RACE_ART_SETUP = 0x91ad0a, XTR_RACE_EXPORT_RESULTS = 0x91923e,
};

typedef void (*XtrRaceMemoryQuery)(void *context, XtrCallbackState *frame, uint32_t entry);

typedef struct {
    XtrDisplayConfig display;
    XtrRaceMemoryQuery query_fast_memory;
    void (*release_buffer)(void *context, uint32_t address);
    void (*start_sound)(void *context);
    void (*stop_sound)(void *context);
    void (*record_export)(void *context, unsigned deferred);
} XtrRaceSession;

void xtr_race_clear_keys(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_race_session_defaults(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_race_session_bind_art(XtrCallbackState *frame, XtrEffectMemory memory,
                               XtrRaceMemoryQuery query, void *context);
XtrEffectFault xtr_race_session_status_art(XtrCallbackState *frame, const XtrRaceSession *session);
XtrEffectFault xtr_race_session_start(XtrCallbackState *frame, const XtrRaceSession *session, const uint8_t *controls);
XtrEffectFault xtr_race_session_finish(XtrCallbackState *frame, const XtrRaceSession *session);

#ifdef __cplusplus
}
#endif
#endif
