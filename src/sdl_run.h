#ifndef XTR_SDL_RUN_H
#define XTR_SDL_RUN_H

#include "control_editor.h"
#include "race_audio.h"
#include "sdl_aspect.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned race_frames;
    bool exited, racing, paused;
} XtrSdlRunState;

typedef struct {
    void *context;
    /* State starts at entry and is refreshed by each successful field. */
    XtrSdlRunState state;
    bool (*tick)(void *, const XtrInputFrame *, XtrSdlRunState *);
    bool (*audio)(void *, int16_t *effects, int16_t *music);
    const uint32_t *(*compose)(void *, unsigned *columns, unsigned *rows);
    bool (*shutdown)(void *);
    XtrAspect aspect;
    void (*set_canvas)(void *, unsigned columns, unsigned rows);
    /* Optional 60 Hz race presentation. The phase is Q16 between the two
       most recent 50 Hz fields and never triggers a tick or audio mix. */
    const uint32_t *(*compose_motion)(void *, unsigned fraction, unsigned *columns, unsigned *rows);
} XtrSdlRunHooks;

typedef enum {
    XTR_SDL_RUN_OK,
    XTR_SDL_RUN_GAME_ERROR,
    XTR_SDL_RUN_CREATE_ERROR,
    XTR_SDL_RUN_PRESENT_ERROR
} XtrSdlRunStatus;

typedef struct {
    XtrSdlRunStatus status;
    char detail[256];
} XtrSdlRunResult;

/* A zero limit runs until the window or game closes. A field is always 20 ms. */
XtrSdlRunResult xtr_sdl_run(const XtrSdlRunHooks *, int width, int height, unsigned limit);

#ifdef __cplusplus
}
#endif
#endif
