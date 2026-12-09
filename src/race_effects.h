#ifndef XTR_RACE_EFFECTS_H
#define XTR_RACE_EFFECTS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_TRANSIENT_SLOTS = 48, XTR_TRANSIENT_BYTES = 18, XTR_EFFECT_OBJECT_BYTES = 16 };
enum { XTR_DUST_CARS = 8, XTR_DUST_BANK_BYTES = 0x1e8 };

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

bool xtr_tick_transient_effects(XtrEffectMemory memory, XtrTransientState *state,
                              uint8_t slots[XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES]);
bool xtr_tick_race_dust(uint8_t dust[XTR_DUST_CARS * XTR_DUST_BANK_BYTES], uint32_t field, uint16_t effect_clock);

#ifdef __cplusplus
}
#endif
#endif
