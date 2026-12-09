#ifndef XTR_RACE_SFX_H
#define XTR_RACE_SFX_H

#include <stdbool.h>
#include <stdint.h>
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_SFX_CHANNELS = 4 };

typedef struct {
    uint16_t words;
    uint16_t period;
    uint8_t flags;
} XtrSfxSample;

typedef struct {
    uint32_t sample;
    uint16_t ticks;
    uint16_t period;
    uint8_t flags;
    uint8_t owner;
    bool silence_after_sample;
} XtrSfxVoice;

typedef struct {
    int16_t speed;
    int16_t engine_level;
    int16_t mode;
    int16_t motion_state;
    uint8_t cue;
    uint8_t stop;
} XtrSfxCar;

typedef struct {
    XtrSfxVoice voice[XTR_SFX_CHANNELS];
    XtrSfxCar car[XTR_SFX_CHANNELS];
    uint16_t channel_commit[XTR_SFX_CHANNELS];
    uint16_t free_mask;
    uint16_t pending_mask;
    uint16_t pending_commit;
    uint16_t local_cars;
    uint8_t global_cue;
    uint32_t bank;
} XtrSfxFrame;

typedef bool (*XtrSfxReadSample)(void *context, uint32_t address, XtrSfxSample *sample);

bool xtr_sfx_field(XtrSfxFrame *frame, XtrSfxReadSample read_sample, void *context);
/* False means the original notice-enable bit was clear. A missing
 * sample leaves the pending notice unchanged. */
bool xtr_queue_race_notice(XtrEffectMemory memory);

#ifdef __cplusplus
}
#endif

#endif
