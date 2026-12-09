#ifndef XTR_RACE_TRACK_CONTACT_H
#define XTR_RACE_TRACK_CONTACT_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_TRACK_SCAN_START, XTR_TRACK_SCAN_RESUME,
} XtrTrackScanEntry;

typedef enum {
    XTR_TRACK_NO_CONTACT, XTR_TRACK_OBJECT_CONTACT, XTR_TRACK_UNDERSIDE_CRASH,
} XtrTrackContactResult;

/* The response code still shares the scan's probe and arithmetic scratch. */
typedef struct {
    uint32_t probe_x, probe_z, axis_limit, distance, radius_squared;
    uint32_t art, object, definition, reach, x_squared;
    uint16_t remaining;
    uint8_t condition;
    unsigned glances;
} XtrTrackContact;

XtrTrackContactResult xtr_scan_track_contact(XtrEffectMemory memory, uint32_t car,
                                             uint32_t x, uint32_t z, XtrTrackScanEntry entry,
                                             XtrTrackContact *scan);

#ifdef __cplusplus
}
#endif
#endif
