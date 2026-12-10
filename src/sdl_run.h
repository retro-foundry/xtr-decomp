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
    const uint32_t *pixels;
    unsigned columns, rows, pitch; /* Pitch in pixels, including row padding. */
} XtrSdlFrame;

typedef struct {
    void *context;
    /* State starts at entry and is refreshed by each successful field. */
    XtrSdlRunState state;
    bool (*tick)(void *, const XtrInputFrame *, XtrSdlRunState *);
    bool (*audio)(void *, int16_t *effects, int16_t *music);
    XtrSdlFrame (*compose)(void *);
    bool (*shutdown)(void *);
    XtrAspect aspect;
    bool (*set_canvas)(void *, unsigned columns, unsigned rows);
    /* Optional independent race presentation. The phase is Q16 between the two
       most recent 50 Hz fields and never triggers a tick or audio mix. */
    XtrSdlFrame (*compose_motion)(void *, unsigned fraction);
    bool fixed_render_rate; /* False follows the active display. */
    unsigned render_hz;    /* A fixed zero is uncapped. */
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
