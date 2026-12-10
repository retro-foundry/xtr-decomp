#include "sdl_run.h"
#include "sdl_view.h"

#include "race_canvas.h"

#include <SDL3/SDL.h>
#include <stdio.h>

enum { FIELD_MS = 20 };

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
    Uint64 deadline = SDL_GetTicks();
    uint8_t key_edge = 0;
    int previous_w = 0, previous_h = 0;
    unsigned requested = (unsigned)width;
    for (unsigned fields = 0; !state.exited && (!limit || fields < limit);) {
        SDL_Event event;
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
                } else if (!key_edge) key_edge = xtr_sdl_raw_key(event.key.scancode);
            }
            if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED)
                xtr_sdl_gamepad_change(view, event.gdevice.which, event.type == SDL_EVENT_GAMEPAD_ADDED);
        }
        const Uint64 now = SDL_GetTicks();
        if (now < deadline) {
            const Uint64 wait = deadline - now;
            SDL_Delay((Uint32)(wait < 2 ? wait : 2));
            continue;
        }
        int output_w, output_h;
        if (!xtr_sdl_view_size(view, &output_w, &output_h)) {
            result = display_error(XTR_SDL_RUN_PRESENT_ERROR);
            break;
        }
        const bool resized = output_w != previous_w || output_h != previous_h;
        previous_w = output_w;
        previous_h = output_h;
        if (resized && hooks->set_columns && output_w > 0 && output_h > 0) {
            requested = xtr_aspect_columns(hooks->aspect, output_w, output_h);
            if (!requested) {
                result.status = XTR_SDL_RUN_PRESENT_ERROR;
                snprintf(result.detail, sizeof(result.detail), "Aspect needs more than %u source columns",
                         XTR_RACE_MAX_COLUMNS);
                break;
            }
            hooks->set_columns(hooks->context, requested);
        }
        const unsigned previous_race_frame = state.race_frames;
        const XtrInputFrame input = xtr_sdl_input(view, key_edge);
        key_edge = 0;
        if (!hooks->tick(hooks->context, &input, &state) || !queue_audio(&audio, hooks, state.racing)) {
            result.status = XTR_SDL_RUN_GAME_ERROR;
            break;
        }
        deadline += FIELD_MS;
        if (deadline < now) deadline = now;
        ++fields;
        if (output_w <= 0 || output_h <= 0) continue;
        if (!resized && state.racing && !state.paused && previous_race_frame == state.race_frames) continue;
        unsigned columns = (unsigned)width;
        const uint32_t *pixels = hooks->compose(hooks->context, &columns);
        if (!pixels) {
            result.status = XTR_SDL_RUN_GAME_ERROR;
            break;
        }
        /* A resize takes effect on the next published race frame. Fit a held
           frame at its own ratio while the simulation is paused or frame-capped. */
        const XtrAspect aspect = columns == requested ? hooks->aspect :
            (XtrAspect){XTR_ASPECT_FIXED, columns, (uint32_t)height};
        const XtrDisplayRect dest = xtr_aspect_fit(aspect, output_w, output_h);
        if (!xtr_sdl_view_present_canvas(view, pixels, (int)columns, dest)) {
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
