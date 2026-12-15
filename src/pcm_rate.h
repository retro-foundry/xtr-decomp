#ifndef XTR_PCM_RATE_H
#define XTR_PCM_RATE_H

#ifdef __amigaos__
enum { XTR_PCM_RATE = 32000 };
#else
enum { XTR_PCM_RATE = 48000 };
#endif

#endif
