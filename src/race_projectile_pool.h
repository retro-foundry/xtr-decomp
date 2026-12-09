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

typedef struct {
    XtrEffectSpawn effect;
    uint32_t x, z;
    uint16_t art_or_height;
    bool suppressed;
} XtrCarWreck;

/* Pool operations maintain the original list counters and untouched
 * record fields. Return false only for inconsistent lists. */
bool xtr_mark_primary_sprite_boundary(XtrEffectMemory memory, bool *extend);
bool xtr_launch_projectile_sprite(XtrEffectMemory memory, uint32_t car, bool forward, XtrProjectileLaunch *launch);
bool xtr_allocate_projectile(XtrEffectMemory memory, uint32_t car, uint32_t sprite,
                             uint16_t kind, uint16_t heading, XtrProjectileAllocation *allocation);
typedef struct {
    uint32_t sprite, position;
    uint16_t previous_last;
} XtrReleasedProjectile;
bool xtr_release_primary_projectile(XtrEffectMemory memory, uint32_t slot, uint32_t sprite, bool mark_boundary,
                                    XtrReleasedProjectile *released);
bool xtr_park_projectile(XtrEffectMemory memory, uint32_t car, uint32_t position, uint16_t kind,
                          uint16_t launch_kind, XtrProjectileLaunch *launch, XtrProjectileAllocation *allocation);
bool xtr_land_moving_projectile(XtrEffectMemory memory, uint32_t slot, uint32_t sprite,
                                uint16_t scan_counter, XtrProjectileLaunch *launch,
                                XtrProjectileAllocation *allocation);

bool xtr_replace_projectile_sprite(XtrEffectMemory memory, uint32_t sprite, bool short_animation,
                                   XtrEffectSpawn *spawn);
bool xtr_raise_primary_debris(XtrEffectMemory memory, uint32_t sprite, uint32_t car,
                              XtrEffectSpawn *spawn, uint16_t *speed);
typedef struct {
    XtrEffectSpawn spawn;
    uint16_t vertical_or_offset, speed;
    bool below_floor;
} XtrTrackDebris;
bool xtr_break_track_sprite(XtrEffectMemory memory, uint32_t sprite, uint32_t prototype,
                             uint32_t car, bool fade, XtrTrackDebris *debris);
bool xtr_push_track_sprite(XtrEffectMemory memory, uint32_t object, uint32_t prototype,
                           uint32_t car, bool *extend);
bool xtr_spawn_track_effect(XtrEffectMemory memory, uint32_t x, uint32_t z, uint32_t art, XtrEffectSpawn *spawn);
bool xtr_trigger_car_wreck(XtrEffectMemory memory, uint32_t car, XtrCarWreck *wreck);
void xtr_set_quiet_wreck_mode(XtrEffectMemory memory, uint32_t car);
void xtr_clear_car_collision_motion(XtrEffectMemory memory, uint32_t car, uint32_t *x, uint32_t *z);

#ifdef __cplusplus
}
#endif
#endif
