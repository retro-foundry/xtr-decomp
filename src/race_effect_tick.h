#ifndef XTR_RACE_EFFECT_TICK_H
#define XTR_RACE_EFFECT_TICK_H

#include "callback_state.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_EFFECT_PROJECTILE_FIELD = 0x91841c, XTR_EFFECT_PROJECTILE_EXPIRE = 0x91844a,
    XTR_EFFECT_DUST_FIELD = 0x918994,
};

typedef struct {
    const char *reason; /* Null on success. */
    uint32_t address;
} XtrEffectFault;

XtrEffectFault xtr_effect_tick_palette(XtrCallbackState *frame, XtrEffectMemory memory, uint32_t *palette);
XtrEffectFault xtr_effect_tick_course_objects(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_effect_tick_transients(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_effect_tick_dust(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_effect_expire_projectile(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_effect_tick_projectiles(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
