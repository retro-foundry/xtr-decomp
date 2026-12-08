#include "race_sfx.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

enum { BANK = 0x1000, ENGINE = BANK + 12, REMOTE_ENGINE = BANK + 24, CUE = BANK + 36, PINNED = BANK + 48 };

static bool descriptor(void *context, uint32_t address, XtrSfxSample *sample)
{
    (void)context;
    switch (address) {
    case ENGINE: *sample = (XtrSfxSample){100, 494, 0x91}; return true;
    case REMOTE_ENGINE: *sample = (XtrSfxSample){100, 400, 0x21}; return true;
    case CUE: *sample = (XtrSfxSample){2000, 400, 0x09}; return true;
    case PINNED: *sample = (XtrSfxSample){2000, 400, 0x89}; return true;
    default: return false;
    }
}

static XtrSfxFrame frame(void)
{
    return (XtrSfxFrame){.bank = BANK, .local_cars = 1, .channel_commit = {1, 2, 4, 8}};
}

int main(void)
{
    XtrSfxFrame state = frame();
    state.car[0].cue = 1;
    state.global_cue = 3;
    /* A pinned request leaves availability alone. The global request can
     * then select the same formerly free channel and flag engine restart. */
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.pending_mask == 1 && state.pending_commit == 1 && state.free_mask == 14);
    CHECK(state.voice[0].sample == CUE && state.voice[0].owner == 0x11 && state.voice[0].ticks == 11);
    CHECK(!state.car[0].cue && !state.global_cue);

    state = frame();
    state.voice[0] = (XtrSfxVoice){.sample = CUE, .flags = 9, .owner = 0x11, .ticks = 1};
    state.global_cue = 3;
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.pending_mask == 3 && state.voice[0].sample == ENGINE && state.voice[1].sample == CUE);

    state = frame();
    state.voice[0] = (XtrSfxVoice){.sample = ENGINE, .flags = 0x91, .owner = 1, .period = 494};
    state.car[0].speed = -2048;
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.voice[0].period == 342);
    state.car[0].mode = 12;
    state.car[0].motion_state = 7;
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.voice[0].period == 386);
    state.car[0].speed = INT16_MIN;
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.voice[0].period == 124);

    state = frame();
    state.car[0].engine_level = 70;
    state.voice[0].flags = 4; /* Reserved. Remote engine must use the next slot. */
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.voice[1].sample == REMOTE_ENGINE && state.voice[1].flags == 0x21);
    state.car[0].engine_level = 69;
    CHECK(xtr_sfx_field(&state, descriptor, NULL));
    CHECK(state.voice[1].flags == 9 && state.voice[1].silence_after_sample);

    state = frame();
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i)
        state.voice[i].flags = 1;
    state.global_cue = 3;
    CHECK(xtr_sfx_field(&state, descriptor, NULL) && !state.pending_mask && !state.global_cue);
    state.global_cue = 4;
    CHECK(xtr_sfx_field(&state, descriptor, NULL) && state.pending_mask == 1);
    CHECK(state.voice[0].sample == PINNED);
    return EXIT_SUCCESS;
}
