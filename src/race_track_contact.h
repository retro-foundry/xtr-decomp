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

typedef enum {
    XTR_TRACK_VALUE, XTR_TRACK_SOLID, XTR_TRACK_FADE, XTR_TRACK_SPIN, XTR_TRACK_PUSH, XTR_TRACK_RESPONSE_COUNT,
} XtrTrackResponseKind;

typedef struct {
    XtrTrackResponseKind kind;
    uint16_t value, type, driver;
} XtrTrackResponse;

typedef struct {
    uint32_t x, z, final_x, final_z, final_z_origin, timer;
    uint16_t speed_step, drift_step, heading;
} XtrTrackRebound;

XtrTrackResponse xtr_track_response(XtrEffectMemory memory, uint32_t object, uint32_t definition, uint32_t car);
void xtr_collect_track_value(XtrEffectMemory memory, uint32_t car, uint16_t value);
bool xtr_spin_from_track_hit(XtrEffectMemory memory, uint32_t car);
XtrTrackRebound xtr_rebound_from_track(XtrEffectMemory memory, uint32_t car);

#ifdef __cplusplus
}
#endif
#endif
