#include "sdl_game.h"

typedef struct {
    XtrGame *game;
    uint32_t screen[XTR_CHUNKY_PIXELS];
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

static const uint32_t *compose(void *ctx)
{
    Player *p = ctx;
    return xtr_game_compose(p->game, p->screen) ? p->screen : NULL;
}

static bool shutdown(void *ctx)
{
    Player *p = ctx;
    return xtr_game_shutdown(p->game);
}

XtrSdlRunResult xtr_sdl_play(XtrGame *g, unsigned limit)
{
    Player player = {.game = g};
    const XtrSdlRunHooks hooks = {&player, run_state(g), tick, audio, compose, shutdown};
    return xtr_sdl_run(&hooks, XTR_CHUNKY_WIDTH, XTR_CHUNKY_HEIGHT, limit);
}
