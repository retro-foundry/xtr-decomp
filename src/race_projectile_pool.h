#ifndef XTR_RACE_PROJECTILE_POOL_H
#define XTR_RACE_PROJECTILE_POOL_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_PRIMARY_SPRITES = 40, XTR_TRANSIENT_SPRITES = 150 };

typedef struct {
    uint32_t sprite, x, z, sine_offset, cosine_offset;
    uint16_t previous_last, heading, scale;
    bool full;
} XtrProjectileLaunch;

typedef struct {
    uint32_t slot;
    uint16_t previous_last;
} XtrProjectileAllocation;

typedef struct {
    uint32_t sprite, controller;
    uint16_t original_sprite_last, previous_controller_last;
} XtrEffectSpawn;

/* Pool operations maintain the original list counters and untouched
 * record fields. Return false only for inconsistent lists. */
bool xtr_mark_primary_sprite_boundary(XtrEffectMemory memory, bool *extend);
bool xtr_launch_projectile_sprite(XtrEffectMemory memory, uint32_t car, bool forward, XtrProjectileLaunch *launch);
bool xtr_allocate_projectile(XtrEffectMemory memory, uint32_t car, uint32_t sprite,
                             uint16_t kind, uint16_t heading, XtrProjectileAllocation *allocation);
bool xtr_land_moving_projectile(XtrEffectMemory memory, uint32_t slot, uint32_t sprite,
                                uint16_t scan_counter, XtrProjectileLaunch *launch,
                                XtrProjectileAllocation *allocation);

bool xtr_replace_projectile_sprite(XtrEffectMemory memory, uint32_t sprite, bool short_animation,
                                   XtrEffectSpawn *spawn);
bool xtr_spawn_track_effect(XtrEffectMemory memory, uint32_t x, uint32_t z, uint32_t art, XtrEffectSpawn *spawn);

#ifdef __cplusplus
}
#endif
#endif
