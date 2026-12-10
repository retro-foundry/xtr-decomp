#ifndef XTR_SDL_GAME_H
#define XTR_SDL_GAME_H

#include "game_runtime.h"
#include "sdl_run.h"

#ifdef __cplusplus
extern "C" {
#endif

XtrSdlRunResult xtr_sdl_play(XtrGame *, unsigned limit, XtrAspect, bool smooth);

#ifdef __cplusplus
}
#endif
#endif
