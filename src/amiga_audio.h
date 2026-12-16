#ifndef XTR_AMIGA_AUDIO_H
#define XTR_AMIGA_AUDIO_H

#include "game_runtime.h"

typedef struct XtrAmigaAudio XtrAmigaAudio;
typedef struct {
    unsigned submitted, underruns, dropped, errors;
} XtrAmigaAudioStats;

XtrAmigaAudio *xtr_amiga_audio_open(void);
void xtr_amiga_audio_field(XtrAmigaAudio *, XtrGame *);
XtrAmigaAudioStats xtr_amiga_audio_stats(const XtrAmigaAudio *);
const char *xtr_amiga_audio_name(const XtrAmigaAudio *);
void xtr_amiga_audio_close(XtrAmigaAudio *);

#endif
