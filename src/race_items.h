#ifndef XTR_RACE_ITEMS_H
#define XTR_RACE_ITEMS_H

#include "race_projectile_pool.h"
#include "race_ai.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_ITEM_PASS, XTR_ITEM_BUTTON, XTR_ITEM_BLINK, XTR_ITEM_CLEAR, XTR_ITEM_WAIT,
    XTR_ITEM_ROLL, XTR_ITEM_STAGE, XTR_ITEM_HELD, XTR_ITEM_REDRAW,
} XtrItemStep;

typedef struct {
    XtrItemStep step;
    uint32_t dispatch, table;
    uint16_t state, timer, rolls, item, draw;
} XtrItemSelection;

bool xtr_tick_race_item(XtrEffectMemory memory, uint32_t car, bool forced, uint8_t controls,
                        XtrItemSelection *selection);
bool xtr_redraw_race_item(XtrEffectMemory memory, uint32_t car, XtrItemSelection *selection);

typedef enum { XTR_PICKUP_INELIGIBLE, XTR_PICKUP_MISSING, XTR_PICKUP_COLLECTED } XtrPickupStep;

typedef struct {
    XtrPickupStep step;
    uint32_t cell, previous_tile;
    XtrItemSelection selection;
    uint16_t restored;
} XtrSurfacePickup;

bool xtr_collect_surface_pickup(XtrEffectMemory memory, uint32_t car, uint32_t x, uint32_t z,
                               XtrSurfacePickup *pickup);

typedef struct {
    XtrProjectileLaunch launch, completed;
    XtrProjectileAllocation allocation;
    uint32_t field, last_shot;
    uint16_t heading_before, heading_offset, heading_after, shot_speed;
    unsigned fired;
    bool refused, wrapped;
} XtrItemVolley;

/* These items share the forward launch and first-free allocation. */
bool xtr_fire_item_volley(XtrEffectMemory memory, uint32_t car, unsigned item, XtrItemVolley *volley);

typedef struct {
    XtrProjectileLaunch launch;
    XtrProjectileAllocation allocation;
    uint32_t art;
    uint16_t speed, shot_speed, race_mode, waypoint, draw_range;
} XtrSingleItem;

/* Launch or place one object. Kind 9 owns a sprite but no projectile slot. */
bool xtr_fire_single_item(XtrEffectMemory memory, uint32_t car, unsigned item, XtrSingleItem *shot);

typedef struct {
    XtrProjectileLaunch launch;
    XtrProjectileAllocation allocation;
    XtrBearingLookup lookup;
    uint32_t target, dx, dz, nearest_squared, last_x_squared;
    uint16_t heading, speed, race_mode;
    int32_t half_x, half_z;
} XtrHomingItem;

bool xtr_fire_homing_item(XtrEffectMemory memory, uint32_t car, XtrHomingItem *item);

typedef struct {
    XtrReleasedProjectile release;
    XtrProjectileLaunch launch, completed;
    XtrProjectileAllocation allocation;
    uint32_t previous, field, slot;
    unsigned placed;
    bool triggered, refused;
} XtrPlantedItem;

bool xtr_tick_planted_item(XtrEffectMemory memory, uint32_t car, uint16_t launch_kind, XtrPlantedItem *item);

typedef struct {
    XtrPlantedItem explosion;
    uint32_t handling_offset;
    uint16_t item, handling;
} XtrRecoveryItem;

bool xtr_clear_recovery_item(XtrEffectMemory memory, uint32_t car, uint16_t launch_kind, XtrRecoveryItem *item);

typedef struct {
    XtrProjectileAllocation allocation;
    uint32_t field;
    uint16_t speed;
} XtrTimedItem;

bool xtr_start_timed_item(XtrEffectMemory memory, uint32_t car, uint32_t sprite,
                          uint16_t heading, unsigned item, XtrTimedItem *effect);

typedef enum { XTR_ITEM_MOTION_STEERING, XTR_ITEM_MOTION_KEEP_DELTA, XTR_ITEM_MOTION_RESET } XtrItemMotionStep;

typedef struct {
    uint32_t field, previous;
    XtrItemMotionStep step;
} XtrItemMotion;

void xtr_start_item_jump(XtrEffectMemory memory, uint32_t car);
XtrItemMotion xtr_tick_item_jump(XtrEffectMemory memory, uint32_t car);
uint16_t xtr_start_held_marker(XtrEffectMemory memory, uint32_t car);

#ifdef __cplusplus
}
#endif
#endif
