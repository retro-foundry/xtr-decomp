#ifndef XTR_RACE_MUSIC_H
#define XTR_RACE_MUSIC_H

#include "callback_state.h"
#include "menu_frontend.h"
#include "race_audio.h"
#include "race_effects.h"
#include "tracker.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RACE_MUSIC_PREPARE = 0x91fa90, XTR_RACE_MUSIC_STOP = 0x91fc54,
    XTR_RACE_MUSIC_GREEN = 0x91fcf0, XTR_RACE_MUSIC_TOGGLE = 0x91fcfa,
};

typedef struct {
    XtrMenuMemory memory;
    XtrRaceAudio *effects;
    XtrMusic *player;
} XtrRaceMusicHost;

void xtr_race_music_prepare(XtrCallbackState *, XtrRaceMusicHost);
void xtr_race_music_stop(XtrCallbackState *, XtrRaceMusicHost);
void xtr_race_music_leave_scene(XtrCallbackState *, XtrRaceMusicHost);
/* Returns an invalid armed module's address or zero on success. */
uint32_t xtr_race_music_toggle(XtrCallbackState *, XtrRaceMusicHost);
uint32_t xtr_race_music_green(XtrCallbackState *, XtrRaceMusicHost);
void xtr_race_music_notice(XtrCallbackState *, XtrRaceMusicHost, XtrEffectMemory);

#ifdef __cplusplus
}
#endif
#endif
