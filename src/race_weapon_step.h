#ifndef XTR_RACE_WEAPON_STEP_H
#define XTR_RACE_WEAPON_STEP_H

#include "callback_state.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_WEAPON_VOLLEY = 0x915c3e, XTR_WEAPON_SPREAD = 0x915d36, XTR_WEAPON_BALLISTIC = 0x9157da,
    XTR_WEAPON_REPEAT = 0x916162, XTR_WEAPON_HOMING = 0x9159dc, XTR_WEAPON_PLANTED = 0x915e44,
    XTR_WEAPON_SHIELD = 0x9160c0, XTR_WEAPON_BOOST = 0x916082, XTR_WEAPON_CAMOUFLAGE = 0x916130,
    XTR_WEAPON_JUMP = 0x91601c, XTR_WEAPON_JUMP_TICK = 0x9160f0, XTR_WEAPON_STEERING_MARKER = 0x91603e,
    XTR_WEAPON_CLEAR_RECOVERY = 0x917ddc,
    XTR_PROJECTILE_BURST = 0x914cfc, XTR_PROJECTILE_SHORT_BURST = 0x914dda, XTR_PROJECTILE_TRACK_BURST = 0x914eb0,
    XTR_PROJECTILE_TRACK_DEBRIS = 0x914af6, XTR_PROJECTILE_TRACK_FADE = 0x914c04, XTR_PROJECTILE_WRECK = 0x91505e,
    XTR_PROJECTILE_REAR = 0x917c66, XTR_PROJECTILE_FORWARD = 0x917cf6, XTR_PROJECTILE_ALLOCATE = 0x917d8e,
    XTR_PROJECTILE_MARK_BOUNDARY = 0x918b6e,
};

bool xtr_weapon_step(XtrCallbackState *frame, XtrEffectMemory memory, uint32_t entry);
bool xtr_weapon_clear_recovery(XtrCallbackState *frame, XtrEffectMemory memory);

/* The callback owner consumes the return continuation for standalone actions.
 * Contact handlers also reuse effect spawn and wreck without a stack call. */
bool xtr_projectile_action(XtrCallbackState *frame, XtrEffectMemory memory, uint32_t entry);
bool xtr_projectile_spawn(XtrCallbackState *frame, XtrEffectMemory memory, uint32_t entry);
bool xtr_projectile_wreck(XtrCallbackState *frame, XtrEffectMemory memory);
bool xtr_projectile_land(XtrCallbackState *frame, XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif
#endif
