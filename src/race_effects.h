#ifndef XTR_RACE_EFFECTS_H
#define XTR_RACE_EFFECTS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_TRANSIENT_SLOTS = 48, XTR_TRANSIENT_BYTES = 18, XTR_EFFECT_OBJECT_BYTES = 16 };
enum { XTR_DUST_CARS = 8, XTR_DUST_BANK_BYTES = 0x1e8 };
enum {
    XTR_PROJECTILE_SLOTS = 41, XTR_PROJECTILE_BYTES = 36,
    XTR_PROJECTILES_DONE = -1, XTR_PROJECTILES_INVALID = -2,
};

typedef struct {
    void *context;
    uint8_t *(*memory)(void *, uint32_t address, uint32_t bytes);
    uint32_t vectors, decay_sprite_bank;
} XtrEffectMemory;

typedef struct {
    uint16_t active_last, object_last;
    unsigned visited;
    uint32_t last_object;
    uint16_t last_kind;
} XtrTransientState;

typedef struct {
    unsigned cursor, remaining;
} XtrProjectileScan;

typedef struct {
    uint16_t previous_life, life;
    bool expired;
} XtrProjectileClock;

typedef struct {
    uint32_t x, z;
    uint16_t heading;
    bool on_course;
} XtrProjectileMove;

bool xtr_tick_transient_effects(XtrEffectMemory memory, XtrTransientState *state,
                              uint8_t slots[XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES]);
bool xtr_tick_race_dust(uint8_t dust[XTR_DUST_CARS * XTR_DUST_BANK_BYTES], uint32_t field, uint16_t effect_clock);
int xtr_next_projectile(XtrProjectileScan *scan, const uint8_t slots[XTR_PROJECTILE_SLOTS * XTR_PROJECTILE_BYTES]);
XtrProjectileClock xtr_tick_projectile_clock(uint8_t slot[XTR_PROJECTILE_BYTES]);
uint32_t xtr_retire_projectile(uint8_t slot[XTR_PROJECTILE_BYTES], uint8_t active_last[2]);
XtrProjectileMove xtr_move_straight_projectile(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                                             uint16_t speed);
void xtr_tick_car_effect(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                         uint8_t active_last[2], uint32_t handling_table, bool restore_handling);
void xtr_flash_projectile(XtrEffectMemory memory, const uint8_t slot[XTR_PROJECTILE_BYTES],
                           uint16_t field_effect, uint32_t dark_art, uint32_t light_art);

#ifdef __cplusplus
}
#endif
#endif
