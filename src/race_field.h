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

bool xtr_race_publish_buffers(uint16_t queued, uint16_t drawing, XtrRaceRing *next);
XtrFieldContinuation xtr_race_after_publication(bool done, bool display_pending, bool peer_pending);

#ifdef __cplusplus
}
#endif
#endif
