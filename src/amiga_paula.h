#ifndef XTR_AMIGA_PAULA_H
#define XTR_AMIGA_PAULA_H

#include "amiga_audio.h"

typedef struct XtrAmigaPaula XtrAmigaPaula;

XtrAmigaPaula *xtr_amiga_paula_open(void);
void xtr_amiga_paula_field(XtrAmigaPaula *, XtrGame *);
XtrAmigaAudioStats xtr_amiga_paula_stats(const XtrAmigaPaula *);
void xtr_amiga_paula_close(XtrAmigaPaula *);

#endif
