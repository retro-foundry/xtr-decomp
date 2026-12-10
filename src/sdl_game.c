#include "sdl_game.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    XtrGame *game;
    uint32_t screen[XTR_CHUNKY_PIXELS];
    uint32_t *wide;
    unsigned capacity;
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

static const uint32_t *compose(void *ctx, unsigned *columns)
{
    Player *p = ctx;
    *columns = xtr_game_frame_width(p->game);
    uint32_t *pixels = p->screen;
    if (*columns > XTR_CHUNKY_WIDTH) {
        if (*columns > p->capacity) {
            uint32_t *next = realloc(p->wide, (size_t)*columns * XTR_CHUNKY_HEIGHT * sizeof *next);
            if (!next) {
                p->game->error.kind = XTR_GAME_NO_MEMORY;
                snprintf(p->game->error.detail, sizeof p->game->error.detail,
                         "Unable to allocate %u-column XTR screen", *columns);
                return NULL;
            }
            p->wide = next;
            p->capacity = *columns;
        }
        pixels = p->wide;
    }
    return xtr_game_compose_frame(p->game, pixels, *columns) ? pixels : NULL;
}

static void set_columns(void *ctx, unsigned columns)
{
    ((Player *)ctx)->game->renderer.output_width = (uint16_t)columns;
}

static bool shutdown(void *ctx)
{
    Player *p = ctx;
    return xtr_game_shutdown(p->game);
}

XtrSdlRunResult xtr_sdl_play(XtrGame *g, unsigned limit, XtrAspect aspect)
{
    Player player = {.game = g};
    const XtrSdlRunHooks hooks = {&player, run_state(g), tick, audio, compose, shutdown, aspect, set_columns};
    const XtrSdlRunResult result = xtr_sdl_run(&hooks, XTR_CHUNKY_WIDTH, XTR_CHUNKY_HEIGHT, limit);
    free(player.wide);
    return result;
}
