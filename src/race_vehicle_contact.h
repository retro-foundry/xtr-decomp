#ifndef XTR_RACE_VEHICLE_CONTACT_H
#define XTR_RACE_VEHICLE_CONTACT_H

#include "callback_state.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned wall_contacts, wall_rebounds, wall_stops;
    unsigned car_contacts, car_impacts, air_bounces, air_reflections, air_crashes, close_crashes, contact_spins;
} XtrVehicleContactStats;

typedef struct {
    XtrEffectMemory memory;
    XtrCallbackState *frame;
    void (*call)(void *context, uint32_t entry);
    XtrVehicleContactStats *trace;
} XtrVehicleContact;

enum {
    XTR_VEHICLE_PROPOSE = 0x916e5e, XTR_VEHICLE_CONTACT = 0x916eb6, XTR_VEHICLE_ACCEPT = 0x916ecc,
    XTR_VEHICLE_SWEEP = 0x913a62, XTR_WALL_NEXT = 0x913b28, XTR_WALL_TEST = 0x913b3a,
    XTR_WALL_HIT = 0x913c26, XTR_WALL_END = 0x913cde, XTR_PEER_TEST = 0x913cf6, XTR_PEER_NEXT = 0x9141a4,
    XTR_PEER_RISING = 0x913d98, XTR_PEER_FALLING = 0x913db4, XTR_PEER_HIGHER = 0x913e94,
    XTR_PEER_LEVEL = 0x913fac, XTR_PEER_IMPULSE = 0x914038,
    XTR_VEHICLE_QUIET = 0x9151f0, XTR_VEHICLE_RESTORE = 0x915210,
};

void xtr_vehicle_contact_step(const XtrVehicleContact *vehicle);
/* Advance through rejected candidates up to the next response or list end. */
void xtr_vehicle_scan_peers(const XtrVehicleContact *vehicle);
void xtr_vehicle_scan_walls(const XtrVehicleContact *vehicle);

#ifdef __cplusplus
}
#endif
#endif
