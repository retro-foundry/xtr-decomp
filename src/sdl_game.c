#include "sdl_game.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    XtrGame *game;
    uint32_t screen[XTR_CHUNKY_PIXELS];
    uint32_t *wide;
    size_t capacity;
} Player;

static XtrSdlRunState run_state(const XtrGame *g)
{
    return (XtrSdlRunState){g->race_frames, xtr_game_exited(g), g->racing, xtr_game_paused(g)};
}

static bool tick(void *ctx, const XtrInputFrame *input, XtrSdlRunState *state)
{
    Player *p = ctx;
    if (!xtr_game_tick(p->game, input)) return false;
    *state = run_state(p->game);
    return true;
}

static bool audio(void *ctx, int16_t *effects, int16_t *music)
{
    Player *p = ctx;
    xtr_game_mix_effects(p->game, effects);
    xtr_game_mix_music(p->game, music);
    return true;
}

static const uint32_t *compose_frame(void *ctx, unsigned *columns, unsigned *rows, bool smooth, unsigned fraction)
{
    Player *p = ctx;
    *columns = xtr_game_frame_width(p->game);
    *rows = xtr_game_frame_height(p->game);
    const size_t needed = (size_t)*columns * *rows;
    uint32_t *pixels = p->screen;
    if (needed > XTR_CHUNKY_PIXELS) {
        if (needed > p->capacity) return NULL;
        pixels = p->wide;
    }
    const bool drawn = smooth ? xtr_game_compose_motion(p->game, fraction, pixels, needed) :
                                xtr_game_compose_frame(p->game, pixels, needed);
    return drawn ? pixels : NULL;
}

static const uint32_t *compose(void *ctx, unsigned *columns, unsigned *rows)
{
    return compose_frame(ctx, columns, rows, false, 0);
}

static const uint32_t *compose_motion(void *ctx, unsigned fraction, unsigned *columns, unsigned *rows)
{
    return compose_frame(ctx, columns, rows, true, fraction);
}

static bool set_canvas(void *ctx, unsigned columns, unsigned rows)
{
    Player *p = ctx;
    XtrRaceRenderer *renderer = &p->game->renderer;
    const size_t pixels = (size_t)columns * (rows ? rows : XTR_CHUNKY_HEIGHT);
    if (pixels > XTR_CHUNKY_PIXELS && pixels > p->capacity) {
        uint32_t *next = realloc(p->wide, pixels * sizeof *next);
        if (!next) goto no_memory;
        p->wide = next;
        p->capacity = pixels;
    }
    if (!xtr_race_configure_canvas(renderer, columns, rows)) goto no_memory;
    return true;

no_memory:
    p->game->error.kind = XTR_GAME_NO_MEMORY;
    snprintf(p->game->error.detail, sizeof p->game->error.detail, "Unable to reserve XTR %ux%u screen buffers",
             columns, rows ? rows : XTR_CHUNKY_HEIGHT);
    return false;
}

static bool shutdown(void *ctx)
{
    Player *p = ctx;
    return xtr_game_shutdown(p->game);
}

XtrSdlRunResult xtr_sdl_play(XtrGame *g, unsigned limit, XtrAspect aspect, bool smooth, bool fixed_rate, unsigned render_hz)
{
    Player player = {.game = g};
    g->renderer.smooth = smooth && aspect.mode != XTR_ASPECT_ORIGINAL;
    const XtrSdlRunHooks hooks = {&player, run_state(g), tick, audio, compose, shutdown, aspect, set_canvas,
                                  g->renderer.smooth ? compose_motion : NULL, fixed_rate, render_hz};
    const XtrSdlRunResult result = xtr_sdl_run(&hooks, XTR_CHUNKY_WIDTH, XTR_CHUNKY_HEIGHT, limit);
    free(player.wide);
    return result;
}
