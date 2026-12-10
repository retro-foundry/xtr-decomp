#include "game_runtime.h"
#include "frame_memory.h"

#include <emscripten.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Keep the ABI shared with web/input.js and make layout changes fail the build. */
_Static_assert(offsetof(XtrInputFrame, key) == 8 && offsetof(XtrInputFrame, pressed_key) == 120 &&
               offsetof(XtrInputFrame, navigation) == 121 && sizeof(XtrInputFrame) == 122,
               "Browser input layout changed");

static XtrGame *game;
static XtrInputFrame input;
static XtrGameError open_error;
static uint32_t *frame;
static size_t frame_capacity;
static unsigned frame_pitch;
static _Alignas(XTR_CACHE_LINE) int16_t pcm[XTR_RACE_PCM_SAMPLES], music[XTR_RACE_PCM_SAMPLES];

EMSCRIPTEN_KEEPALIVE int xtr_web_open(uint32_t seed)
{
    if (game) return 1;
    static const XtrGamePaths paths = {
        "/game/FrontEnd.xtrp", "/game/Race.xtrp", "/game/assets", "/game/packed", "/game/art", "/save",
    };
    memset(&input, 0, sizeof input);
    memset(&open_error, 0, sizeof open_error);
    game = xtr_game_open(&paths, seed, 0, &open_error);
    if (!game) return 0;
    game->renderer.distance = XTR_DRAW_FULL;
    game->renderer.smooth = true;
    return 1;
}

EMSCRIPTEN_KEEPALIVE XtrInputFrame *xtr_web_input(void) { return &input; }
EMSCRIPTEN_KEEPALIVE unsigned xtr_web_raw_key(unsigned key) { return xtr_replay_raw_key(key); }
EMSCRIPTEN_KEEPALIVE unsigned xtr_web_rate(void) { return XTR_RACE_PCM_RATE; }
EMSCRIPTEN_KEEPALIVE unsigned xtr_web_pcm_samples(void) { return XTR_RACE_PCM_SAMPLES; }
EMSCRIPTEN_KEEPALIVE const int16_t *xtr_web_pcm(void) { return pcm; }
EMSCRIPTEN_KEEPALIVE const char *xtr_web_error(void) { return game ? game->error.detail : open_error.detail; }
EMSCRIPTEN_KEEPALIVE unsigned xtr_web_width(void) { return xtr_game_frame_width(game); }
EMSCRIPTEN_KEEPALIVE unsigned xtr_web_height(void) { return xtr_game_frame_height(game); }
EMSCRIPTEN_KEEPALIVE unsigned xtr_web_pitch(void) { return frame_pitch; }
EMSCRIPTEN_KEEPALIVE int xtr_web_racing(void) { return game->racing; }

EMSCRIPTEN_KEEPALIVE int xtr_web_resize(unsigned width, unsigned height)
{
    if (xtr_race_configure_canvas(&game->renderer, width, height)) return 1;
    snprintf(game->error.detail, sizeof game->error.detail, "Unable to configure the %ux%u race display", width, height);
    return 0;
}

/* All original game updates and sound generation are on the same PAL field. */
EMSCRIPTEN_KEEPALIVE int xtr_web_tick(void)
{
    if (!xtr_game_tick(game, &input)) return -1;
    input.pressed_key = 0;
    if (xtr_game_exited(game)) return xtr_game_shutdown(game) ? 0 : -1;
    xtr_game_mix_effects(game, pcm);
    xtr_game_mix_music(game, music);
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) {
        const int sum = pcm[i] + music[i];
        pcm[i] = (int16_t)(sum < INT16_MIN ? INT16_MIN : sum > INT16_MAX ? INT16_MAX : sum);
    }
    return 1;
}

EMSCRIPTEN_KEEPALIVE const uint32_t *xtr_web_draw(unsigned fraction)
{
    if (!xtr_game_prepare_motion(game, fraction)) return NULL;
    frame_pitch = (unsigned)(xtr_cache_pitch(xtr_game_frame_width(game) * sizeof *frame) / sizeof *frame);
    const size_t needed = (size_t)frame_pitch * xtr_game_frame_height(game);
    if (needed > frame_capacity) {
        uint32_t *next = xtr_frame_alloc(needed * sizeof *frame);
        if (!next) {
            snprintf(game->error.detail, sizeof game->error.detail, "Unable to reserve browser framebuffer");
            return NULL;
        }
        xtr_frame_free(frame);
        frame = next;
        frame_capacity = needed;
    }
    return xtr_game_compose_pitched(game, frame, frame_pitch, frame_capacity) ? frame : NULL;
}

EMSCRIPTEN_KEEPALIVE void xtr_web_close(void)
{
    if (game) xtr_game_close(game);
    game = NULL;
    xtr_frame_free(frame);
    frame = NULL;
    frame_capacity = 0;
}
