#include "sdl_run.h"
#include "sdl_view.h"

#include "race_canvas.h"
#include "race_render_live.h"

#include <SDL3/SDL.h>
#include <stdio.h>

enum { FIELD_NS = 20000000 };

typedef struct {
    SDL_AudioStream *stream;
    bool initialized, playing;
} Playback;

static void close_stream(Playback *audio)
{
    if (audio->stream) SDL_DestroyAudioStream(audio->stream);
    audio->stream = NULL;
}

static Playback open_audio(void)
{
    Playback audio = {0};
    audio.initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (audio.initialized) {
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
        const SDL_AudioSpec wanted = {SDL_AUDIO_S16, 2, XTR_RACE_PCM_RATE};
        audio.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &wanted, NULL, NULL);
    }
    const int16_t silence[XTR_RACE_PCM_SAMPLES] = {0};
    /* The stream opens paused. Prime one field before resuming the device. */
    if (!audio.stream || !SDL_PutAudioStreamData(audio.stream, silence, sizeof(silence)) ||
        !SDL_ResumeAudioStreamDevice(audio.stream)) {
        fprintf(stderr, "XTR audio device unavailable - %s\n", SDL_GetError());
        close_stream(&audio);
    }
    return audio;
}

static void stop_audio(Playback *audio)
{
    fprintf(stderr, "XTR audio output stopped - %s\n", SDL_GetError());
    close_stream(audio);
}

static bool queue_audio(Playback *audio, const XtrSdlRunHooks *hooks, bool racing)
{
    if (!audio->stream) return true;
    if (audio->playing && !racing && !SDL_ClearAudioStream(audio->stream)) {
        stop_audio(audio);
        return true;
    }
    audio->playing = racing;
    int16_t field[XTR_RACE_PCM_SAMPLES], music[XTR_RACE_PCM_SAMPLES];
    if (!hooks->audio(hooks->context, field, music)) return false;
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) {
        const int32_t mixed = (int32_t)field[i] + music[i];
        field[i] = (int16_t)(mixed < INT16_MIN ? INT16_MIN : mixed > INT16_MAX ? INT16_MAX : mixed);
    }
    /* The mixers still advance when a full queue requires dropping a field. */
    const int queued = SDL_GetAudioStreamQueued(audio->stream);
    if (queued < 0 || (queued <= (int)(2 * sizeof(field)) &&
                       !SDL_PutAudioStreamData(audio->stream, field, sizeof(field))))
        stop_audio(audio);
    return true;
}

static XtrSdlRunResult display_error(XtrSdlRunStatus status)
{
    XtrSdlRunResult result = {status, {0}};
    snprintf(result.detail, sizeof(result.detail), "%s", SDL_GetError());
    return result;
}

XtrSdlRunResult xtr_sdl_run(const XtrSdlRunHooks *hooks, int width, int height, unsigned limit)
{
    XtrSdlView *view = xtr_sdl_view_create("Ultimate XTreme Racing | Arrows and Space | F11 Fullscreen", width, height);
    if (!view) return display_error(XTR_SDL_RUN_CREATE_ERROR);
    if (!xtr_sdl_view_prepare_aspect(view, hooks->aspect)) {
        const XtrSdlRunResult failed = display_error(XTR_SDL_RUN_CREATE_ERROR);
        xtr_sdl_view_destroy(view);
        return failed;
    }
    Playback audio = open_audio();
    XtrSdlRunResult result = {XTR_SDL_RUN_OK, {0}};
    XtrSdlRunState state = hooks->state;
    Uint64 deadline = SDL_GetTicksNS(), last_field = deadline;
    const bool auto_rate = hooks->compose_motion && !hooks->fixed_render_rate;
    XtrDisplayRate rate = auto_rate ? xtr_sdl_view_refresh(view) : (XtrDisplayRate){hooks->render_hz, 1};
    XtrPresentClock display;
    xtr_present_clock_reset(&display, deadline, rate);
    uint8_t key_edge = 0;
    int previous_w = 0, previous_h = 0;
    unsigned want_width = (unsigned)width, want_height = (unsigned)height;
    XtrDisplayRect viewport = {0};
    bool sampled = false, visible = true, force_present = false, fullscreen = false;
    for (unsigned fields = 0; !state.exited && (!limit || fields < limit);) {
        SDL_Event event;
        bool refresh_changed = false, check_size = false;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                if (!hooks->shutdown(hooks->context)) result.status = XTR_SDL_RUN_GAME_ERROR;
                goto done;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                if (event.key.scancode == SDL_SCANCODE_F11) {
                    if (!xtr_sdl_view_fullscreen(view)) {
                        result = display_error(XTR_SDL_RUN_PRESENT_ERROR);
                        goto done;
                    }
                    check_size = refresh_changed = force_present = true;
                } else if (!key_edge) key_edge = xtr_sdl_raw_key(event.key.scancode);
            }
            if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED)
                xtr_sdl_gamepad_change(view, event.gdevice.which, event.type == SDL_EVENT_GAMEPAD_ADDED);
            if (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || event.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED)
                refresh_changed = true;
            if (event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || event.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)
                check_size = refresh_changed = force_present = true;
            if (event.type == SDL_EVENT_WINDOW_MINIMIZED || event.type == SDL_EVENT_WINDOW_HIDDEN) visible = false;
            if (event.type == SDL_EVENT_WINDOW_RESTORED || event.type == SDL_EVENT_WINDOW_SHOWN ||
                event.type == SDL_EVENT_WINDOW_MAXIMIZED) {
                visible = force_present = check_size = true;
            }
            if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_RESIZED)
                check_size = true;
            if (event.type == SDL_EVENT_RENDER_DEVICE_RESET) {
                if (!xtr_sdl_view_recreate_textures(view)) {
                    result = display_error(XTR_SDL_RUN_PRESENT_ERROR);
                    goto done;
                }
                force_present = true;
            }
        }
        const Uint64 now = SDL_GetTicksNS();
        if (auto_rate && refresh_changed) {
            const XtrDisplayRate current = xtr_sdl_view_refresh(view);
            if (rate.numerator != current.numerator || rate.denominator != current.denominator) {
                rate = current;
                xtr_present_clock_reset(&display, now, rate);
            }
        }
        const bool was_smooth = visible && hooks->compose_motion && sampled && state.racing && !state.paused;
        const Uint64 due = was_smooth && display.next < deadline ? display.next : deadline;
        if (now < due && !check_size && !(visible && force_present)) {
            const Uint64 wait = due - now;
            SDL_DelayPrecise(wait < 2000000 ? wait : 2000000);
            continue;
        }
        int output_w = previous_w, output_h = previous_h;
        const bool field_due = now >= deadline;
        if (check_size) fullscreen = xtr_sdl_view_is_fullscreen(view);
        if ((check_size || field_due) && !xtr_sdl_view_size(view, &output_w, &output_h)) {
            result = display_error(XTR_SDL_RUN_PRESENT_ERROR);
            break;
        }
        const bool resized = output_w != previous_w || output_h != previous_h;
        previous_w = output_w;
        previous_h = output_h;
        if (resized && output_w > 0 && output_h > 0) {
            viewport = xtr_aspect_race_fit(hooks->aspect, output_w, output_h);
            if (hooks->set_canvas && hooks->aspect.mode != XTR_ASPECT_ORIGINAL) {
                const bool native_pixels = viewport.height >= height && viewport.width >= width;
                want_height = native_pixels ? (unsigned)viewport.height : (unsigned)height;
                want_width = native_pixels ? (unsigned)viewport.width : xtr_aspect_columns(hooks->aspect, output_w, output_h);
                sampled = hooks->compose_motion || (native_pixels &&
                          (want_width != (unsigned)width || want_height != (unsigned)height));
            }
            if (!want_width || want_width > XTR_RACE_MAX_COLUMNS || want_height > XTR_RACE_MAX_ROWS ||
                want_width * (uint64_t)want_height > XTR_RACE_MAX_PIXELS) {
                result.status = XTR_SDL_RUN_PRESENT_ERROR;
                snprintf(result.detail, sizeof(result.detail), "XTR display size %dx%d exceeds the native canvas limit",
                         viewport.width, viewport.height);
                break;
            }
            if (hooks->set_canvas && !hooks->set_canvas(hooks->context, want_width, sampled ? want_height : 0)) {
                result.status = XTR_SDL_RUN_GAME_ERROR;
                break;
            }
            if (hooks->set_canvas && !state.racing &&
                !xtr_sdl_view_prepare_canvas(view, (int)want_width, (int)want_height)) {
                result = display_error(XTR_SDL_RUN_PRESENT_ERROR);
                break;
            }
        }
        const unsigned previous_race_frame = state.race_frames;
        if (field_due) {
            const XtrInputFrame input = xtr_sdl_input(view, key_edge);
            key_edge = 0;
            if (!hooks->tick(hooks->context, &input, &state) || !queue_audio(&audio, hooks, state.racing)) {
                result.status = XTR_SDL_RUN_GAME_ERROR;
                break;
            }
            last_field = deadline;
            deadline += FIELD_NS;
            if (deadline < now) {
                last_field = now;
                deadline = now;
            }
            ++fields;
        }
        if (!visible || output_w <= 0 || output_h <= 0) continue;
        const bool smooth = hooks->compose_motion && sampled && state.racing && !state.paused;
        if (smooth && (!was_smooth || force_present)) xtr_present_clock_reset(&display, now, rate);
        const Uint64 after_field = SDL_GetTicksNS();
        if (smooth) {
            if (display.rate && after_field < display.next && !resized) continue;
            if (after_field >= display.next) xtr_present_clock_advance(&display, after_field);
        } else if (!resized && !force_present && (!field_due ||
                   (state.racing && !state.paused && previous_race_frame == state.race_frames))) continue;
        force_present = false;
        const Uint64 since_field = after_field - last_field;
        const unsigned fraction = since_field < FIELD_NS ? (unsigned)(since_field * XTR_RACE_BLEND_ONE / FIELD_NS) :
                                                          XTR_RACE_BLEND_ONE;
        const XtrSdlFrame frame = smooth ? hooks->compose_motion(hooks->context, fraction) : hooks->compose(hooks->context);
        const unsigned columns = frame.columns, rows = frame.rows;
        if (!frame.pixels) {
            result.status = XTR_SDL_RUN_GAME_ERROR;
            break;
        }
        /* The live scene fills its physical viewport 1:1. Keep the
           proportions of a menu or held frame while fitting fullscreen. */
        const bool live = state.racing && (columns != (unsigned)width || rows != (unsigned)height) &&
                          columns == want_width && rows == want_height &&
                          columns == (unsigned)viewport.width && rows == (unsigned)viewport.height;
        XtrDisplayRect dest = viewport;
        if (!live) {
            const bool fit_race = state.racing && hooks->aspect.mode != XTR_ASPECT_ORIGINAL;
            dest = xtr_aspect_fit_picture((int)columns, (int)rows, fit_race ? viewport.width : output_w,
                                         fit_race ? viewport.height : output_h, fullscreen || !state.racing);
            if (fit_race) {
                dest.x += viewport.x;
                dest.y += viewport.y;
            }
        }
        const bool presented = state.racing ?
            xtr_sdl_view_present_pitched(view, frame.pixels, (int)columns, (int)rows, frame.pitch, dest) :
            xtr_sdl_view_present_menu(view, frame.pixels, (int)columns, (int)rows, frame.pitch, dest);
        if (!presented) {
            result = display_error(XTR_SDL_RUN_PRESENT_ERROR);
            break;
        }
    }

done:
    close_stream(&audio);
    if (audio.initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    xtr_sdl_view_destroy(view);
    return result;
}
