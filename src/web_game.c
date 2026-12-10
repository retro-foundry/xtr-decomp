#include "game_runtime.h"
#include "frame_memory.h"
#include "race_export.h"
#include "race_sound_transport.h"
#include "setup_options.h"

#include <emscripten.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Keep the ABI shared with web/input.js and make layout changes fail the build. */
_Static_assert(offsetof(XtrInputFrame, key) == 8 && offsetof(XtrInputFrame, pressed_key) == 120 &&
               offsetof(XtrInputFrame, navigation) == 121 &&
               offsetof(XtrInputFrame, connected_ports) == 122 && sizeof(XtrInputFrame) == 124,
               "Browser input layout changed");

static XtrGame *game;
static XtrInputFrame input;
static XtrGameError open_error;
static uint32_t *frame;
static size_t frame_capacity;
static unsigned frame_pitch;
static _Alignas(XTR_CACHE_LINE) int16_t pcm[XTR_RACE_PCM_SAMPLES], music[XTR_RACE_PCM_SAMPLES];

enum { PREF_BYTES = 106, CONTROL_BYTES = XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS };
static uint8_t saved_controls[CONTROL_BYTES], saved_extended[PREF_BYTES], saved_bank[2];
static uint8_t saved_preferences[11];
static uint8_t saved_screen[XTR_RACE_SCREEN_PROFILE_BYTES];

static uint8_t *save_data(uint32_t address, size_t size)
{
    return xtr_storage_write_span(&game->storage, address, size);
}

static void save_change(const char *name, uint8_t *saved, const uint8_t *current, size_t size,
                        const uint8_t *file, size_t file_size, bool initialize)
{
    if (initialize || (memcmp(saved, current, size) &&
        xtr_front_service_write_setting(&game->services, name, file, (uint32_t)file_size)))
        memcpy(saved, current, size);
}

static void autosave_settings(bool initialize)
{
    const uint8_t *prefs = save_data(XTR_BOOT_PREFERENCES, PREF_BYTES);
    const uint8_t *extended = save_data(XTR_BOOT_EXTENDED_PREFS, PREF_BYTES);
    const uint8_t *controls = save_data(XTR_BOOT_INPUT_MAP, CONTROL_BYTES);
    const uint8_t *bank = save_data(XTR_SETUP_SOUND_BANK, sizeof saved_bank);
    // Only compare persistent options. The file format contains temporary race
    // data (including pointers and random seeds) which never triggers a save.
    const uint8_t options[] = {
        prefs[4], prefs[5], prefs[6], prefs[7], prefs[8], prefs[9],
        prefs[0x10] & (XTR_TRACKER_ENABLED | XTR_SFX_ENABLED), prefs[0x12], prefs[0x13],
        prefs[0x4c], prefs[0x4d],
    };
    _Static_assert(sizeof options == sizeof saved_preferences, "Save option key size changed");
    if (!game->editor.binding)
        save_change(".controls", saved_controls, controls, CONTROL_BYTES, controls, CONTROL_BYTES, initialize);
    save_change(".preferences", saved_preferences, options, sizeof options, prefs, PREF_BYTES, initialize);
    save_change(".extendedprefs", saved_extended, extended, PREF_BYTES, extended, PREF_BYTES, initialize);
    save_change(".soundbank", saved_bank, bank, sizeof saved_bank, bank, sizeof saved_bank, initialize);
}

static void autosave_screen(bool was_racing)
{
    if (!game->racing && !was_racing) return;
    if (was_racing && game->racing && !xtr_game_paused(game)) return;
    const uint8_t *profiles = save_data(game->racing ? XTR_RACE_SCREEN_PROFILES : XTR_BOOT_DISPLAY_PREFS,
                                       sizeof saved_screen);
    if (!was_racing) {
        // Import and defaults are not user edits. Compare the profiles
        // that actually went live, rather than saving every new race.
        memcpy(saved_screen, profiles, sizeof saved_screen);
    } else if (memcmp(saved_screen, profiles, sizeof saved_screen)) {
        uint8_t screen[1024];
        memcpy(screen, profiles, sizeof saved_screen);
        memcpy(screen + sizeof saved_screen, save_data(XTR_BOOT_DISPLAY_PREFS + sizeof saved_screen,
               sizeof screen - sizeof saved_screen), sizeof screen - sizeof saved_screen);
        if (xtr_front_service_write_setting(&game->services, ".scrprefs", screen, sizeof screen))
            memcpy(saved_screen, profiles, sizeof saved_screen);
    }
}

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
    game->front.always_autosave = true;
    xtr_setup_enable_autosave(game->front.draw.memory);
    // Sound Bank is a Setup option, but isn't in the original prefs files.
    uint8_t bank[2];
    if (xtr_front_service_read_setting(&game->services, ".soundbank", bank, sizeof bank) == XTR_FILE_OK &&
        ((unsigned)bank[0] << 8 | bank[1]) < xtr_storage_peek16(&game->storage, XTR_SETUP_SOUND_BANK_COUNT))
        memcpy(save_data(XTR_SETUP_SOUND_BANK, sizeof bank), bank, sizeof bank);
    autosave_settings(true);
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
    const bool was_racing = game->racing;
    if (!xtr_game_tick(game, &input)) return -1;
    input.pressed_key = 0;
    if (!game->racing) autosave_settings(false);
    autosave_screen(was_racing);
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
