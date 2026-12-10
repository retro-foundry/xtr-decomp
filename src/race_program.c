#include "race_program.h"
#include "menu_callback.h"
#include "race_loop.h"

enum { MAX_START_CALLBACKS = 18000000, DISPLACED_SOUND_RELEASE_BYTES = 4 };

XtrRaceProgramFault xtr_race_program_start(const XtrRaceProgram *program)
{
    XtrCallbackState *f = program->frame;
    const XtrMenuMemory m = program->memory;
    const XtrImageFault installed = xtr_race_image_install(program->image, program->heap, program->storage);
    if (installed.reason || installed.file != XTR_FILE_OK)
        return (XtrRaceProgramFault){installed.reason, f->pc, installed.file == XTR_FILE_NO_MEMORY};

    /* The menu has released its display allocation. Reserve the fixed
       Race image before loading samples into the newly free low arena.
       Without a resident MOD, the sound bank can otherwise occupy it. */
    program->load_sound(m.context);
    const XtrRaceAudioResult audio = xtr_race_audio_install(program->audio, program->storage);
    if (audio.error) return (XtrRaceProgramFault){.reason = audio.error, .address = audio.address};

    /* Preserve the caller's live menu frame. Race reads its settings from
       the same library, not from an original-machine register snapshot. */
    for (unsigned i = 7; i-- > 0;) xtr_menu_push(f, m, f->a[i]);
    for (unsigned i = 8; i-- > 0;) xtr_menu_push(f, m, f->d[i]);
    f->d[4] = XTR_RACE_LOW_BASE;
    f->d[5] = XTR_RACE_FAST_BASE;
    f->d[6] = XTR_RACE_FAST_BYTES;
    f->d[7] = XTR_RACE_LOW_BYTES;
    for (unsigned i = 8; i-- > 4;) xtr_menu_push(f, m, f->d[i]);
    f->a[0] = XTR_RACE_FAST_BASE;
    f->a[6] = XTR_FRONT_EXEC_BASE;
    xtr_menu_call_then(f, m, program->image->data.entry, XTR_RACE_RUNSEG_RETURN);
    *program->racing = true;
    *program->awaiting_release = true;
    for (unsigned callbacks = MAX_START_CALLBACKS; *program->racing && f->pc != XTR_RACE_FRAME_PUBLISHED; --callbacks) {
        if (!callbacks) return (XtrRaceProgramFault){.reason = "XTR race did not start or return", .address = f->pc};
        program->step(m.context);
    }
    if (f->pc == XTR_RACE_FRAME_PUBLISHED) program->publish(m.context);
    return (XtrRaceProgramFault){0};
}

XtrRaceProgramFault xtr_race_program_return(const XtrRaceProgram *program)
{
    XtrCallbackState *f = program->frame;
    const XtrMenuMemory m = program->memory;
    /* Race cleanup and result writes have already completed. Release only
       this run's low pool and preserve the already-claimed fast pool. */
    for (unsigned i = 4; i < 8; ++i) f->d[i] = xtr_menu_pop(f, m);
    xtr_race_audio_reset(program->audio);
    const XtrFrontHeapStatus released = xtr_front_heap_release_race_image(program->heap, f);
    if (released != XTR_FRONT_HEAP_OK) {
        const char *reason = released == XTR_FRONT_HEAP_NO_FAST_IMAGE ? "XTR Race return has no reserved fast allocation" :
                                                                      "FrontEnd released an unknown allocation";
        return (XtrRaceProgramFault){.reason = reason, .address = f->pc};
    }
    for (unsigned i = 0; i < 8; ++i) f->d[i] = xtr_menu_pop(f, m);
    for (unsigned i = 0; i < 7; ++i) f->a[i] = xtr_menu_pop(f, m);
    const uint32_t resume = xtr_menu_pop(f, m);
    f->pc = xtr_callback_sum(f, 32, resume, DISPLACED_SOUND_RELEASE_BYTES, false);
    *program->racing = false;
    return (XtrRaceProgramFault){0};
}
