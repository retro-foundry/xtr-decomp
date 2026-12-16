#ifndef XTR_TRACKER_H
#define XTR_TRACKER_H

#include "pcm_rate.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_MUSIC_RATE = XTR_PCM_RATE, XTR_MUSIC_VOICES = 4 };

typedef struct {
    size_t offset;
    unsigned length, loop_start, loop_length, finetune, volume;
} XtrMusicSample;

typedef struct {
    unsigned instrument, sample_start, sample_length, offset_memory;
    unsigned period, output_period, volume, target, slide_speed;
    unsigned command, parameter, note, loop_row, loop_count;
    unsigned vibrato, vibrato_phase;
    unsigned playing_start, playing_length, reload_start, reload_length;
    uint32_t generation;
    uint64_t phase, step;
} XtrMusicVoice;

typedef struct {
    const uint8_t *module;
    XtrMusicSample sample[32];
    XtrMusicVoice voice[XTR_MUSIC_VOICES];
    unsigned orders, order, row, tick, speed, tempo;
    unsigned muted;
    int64_t tick_clock;
    bool playing;
} XtrMusic;

/* The caller owns the immutable module for the duration of playback. */
bool xtr_music_start(XtrMusic *, const uint8_t *, size_t, unsigned order, unsigned muted);
void xtr_music_stop(XtrMusic *);
bool xtr_music_seek(XtrMusic *, unsigned order);
void xtr_music_tick(XtrMusic *);
void xtr_music_advance_field(XtrMusic *);
void xtr_music_mix(XtrMusic *, int16_t *interleaved, size_t frames);

typedef struct {
    XtrMusic player;
    const uint8_t *asset;
    size_t bytes;
} XtrMenuTheme;

/* Logical residency is independent of the caller's immutable asset cache. */
bool xtr_menu_theme_request(XtrMenuTheme *, const uint8_t *, size_t, bool suppressed);
bool xtr_menu_theme_restart(XtrMenuTheme *, bool suppressed);
void xtr_menu_theme_release(XtrMenuTheme *);

#ifdef __cplusplus
}
#endif
#endif
