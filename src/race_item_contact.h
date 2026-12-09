#ifndef XTR_RACE_ITEM_CONTACT_H
#define XTR_RACE_ITEM_CONTACT_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_PRIMARY_CONTACT_BASE = 0x9032d4 };

/* The legacy response arms still receive the last completed geometric
 * check as scratch state. The native scan owns contact choice and order. */
typedef enum {
    XTR_CONTACT_UNCHANGED, XTR_CONTACT_WORD, XTR_CONTACT_COMPARE, XTR_CONTACT_SUM,
} XtrContactResultFlags;

typedef struct {
    uint16_t x, z, axis_limit, reach;
} XtrPrimaryProbe;

typedef struct {
    uint32_t sprite, art, x_squared, distance, radius_squared, handler;
    uint16_t remaining, flags_left, flags_right;
    XtrContactResultFlags flags;
    bool extend;
} XtrPrimaryContact;

/* Scan from the supplied record, or advance once after a response has
 * declined a contact. Empty slots do not consume the active count. */
bool xtr_scan_primary_contact(XtrEffectMemory memory, XtrPrimaryProbe probe, uint32_t car,
                              bool advance, XtrPrimaryContact *contact);

#ifdef __cplusplus
}
#endif
#endif
