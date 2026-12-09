#ifndef XTR_RACE_SOUND_TRANSPORT_H
#define XTR_RACE_SOUND_TRANSPORT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_TRACKER_ENABLED = 1, XTR_SFX_ENABLED = 2,
    XTR_TRACKER_VOICES = 3, XTR_SHARED_SFX_VOICES = 12,
    XTR_AUDIO_VOICES = XTR_TRACKER_VOICES | XTR_SHARED_SFX_VOICES,
    XTR_TRACKER_RESERVED = 4, XTR_SFX_FREE = 2,
};

typedef struct {
    int16_t selection;
    uint8_t flags;
} XtrModuleSetting;

typedef struct {
    uint32_t module;
    uint8_t flags, music_mute, sfx_voice[4];
} XtrRaceSoundTransport;

XtrModuleSetting xtr_adjust_module(int16_t selection, int16_t step, uint16_t count, uint8_t flags);
XtrRaceSoundTransport xtr_prepare_race_sound(uint32_t module, uint8_t flags, int16_t local_cars);
/* Apply only when a module is armed. The launch signal uses this same toggle. */
void xtr_toggle_race_sound(XtrRaceSoundTransport *);

#ifdef __cplusplus
}
#endif
#endif
