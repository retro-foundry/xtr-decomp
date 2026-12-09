#ifndef XTR_RACE_FIELD_H
#define XTR_RACE_FIELD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t shown, queued, drawing;
} XtrRaceRing;

typedef enum {
    XTR_FIELD_WAIT, XTR_FIELD_LEGACY_FINISH, XTR_FIELD_RETURN,
} XtrFieldContinuation;

typedef struct {
    uint16_t elapsed, ready, busy, frames, shown, latched;
} XtrRaceCadence;

typedef enum {
    XTR_CADENCE_WAIT_CAP, XTR_CADENCE_WAIT_DISPLAY, XTR_CADENCE_LATCH,
} XtrCadenceAction;

typedef enum {
    XTR_NOTICE_HOLD, XTR_NOTICE_SHOW, XTR_NOTICE_HIDE,
} XtrRaceNotice;

bool xtr_race_publish_buffers(uint16_t queued, uint16_t drawing, XtrRaceRing *next);
XtrFieldContinuation xtr_race_after_publication(bool done, bool display_pending, bool peer_pending);
XtrCadenceAction xtr_race_cadence_tick(XtrRaceCadence *cadence, uint16_t cap, bool playing);
XtrRaceNotice xtr_race_notice_tick(uint16_t *remaining);
bool xtr_race_control_poll(uint16_t *remaining, uint16_t period);

#ifdef __cplusplus
}
#endif
#endif
