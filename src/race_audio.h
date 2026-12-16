#ifndef XTR_RACE_AUDIO_H
#define XTR_RACE_AUDIO_H

#include "native_storage.h"
#include "pcm_rate.h"
#include "race_sfx.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_RACE_PCM_RATE = XTR_PCM_RATE, XTR_RACE_PCM_SAMPLES = (XTR_RACE_PCM_RATE / 50) * 2 };

typedef struct {
    uint8_t *sample;
    uint32_t size, capacity;
    uint64_t phase;
    unsigned gain;
    uint32_t generation;
} XtrPcmVoice;

typedef struct { uint16_t period; bool loop; } XtrPcmControl;

typedef struct { XtrPcmVoice voice[XTR_SFX_CHANNELS]; } XtrRaceAudio;
typedef struct { const char *error; uint32_t address; } XtrRaceAudioResult;

/* A zero-initialized audio object owns the reusable PCM sample buffers. */
void xtr_race_audio_destroy(XtrRaceAudio *audio);
XtrRaceAudioResult xtr_race_audio_install(XtrRaceAudio *audio, XtrNativeStorage *storage);
void xtr_race_audio_reset(XtrRaceAudio *audio);
void xtr_race_audio_relinquish(XtrRaceAudio *audio, unsigned physical_voices);
XtrRaceAudioResult xtr_race_audio_schedule(XtrRaceAudio *audio, XtrNativeStorage *storage);
XtrRaceAudioResult xtr_race_audio_commit(XtrRaceAudio *audio, XtrNativeStorage *storage);
XtrPcmControl xtr_race_audio_control(const XtrNativeStorage *storage, unsigned voice);
void xtr_race_audio_mix(XtrRaceAudio *audio, const XtrNativeStorage *storage, bool playing,
                        int16_t output[XTR_RACE_PCM_SAMPLES]);

#ifdef __cplusplus
}
#endif
#endif
