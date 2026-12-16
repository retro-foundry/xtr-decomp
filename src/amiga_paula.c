#include "amiga_paula.h"

#include <clib/alib_protos.h>
#include <devices/audio.h>
#include <exec/errors.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

enum { CHANNELS = 4, ATTACK = 0, FIRST_LOOP = 1, SECOND_LOOP = 2, REQUESTS = 3 };
typedef enum { SILENT, EFFECT, MUSIC } VoiceOwner;

/* IOAudio is first so a reply message identifies its completed write. */
typedef struct {
    struct IOAudio io;
    bool pending, cancelled;
} Write;

typedef struct {
    Write write[REQUESTS];
    uint32_t generation;
    VoiceOwner owner;
    uint8_t *effect;
    uint32_t effect_capacity;
    unsigned period, volume, loop_slot, loop_start, loop_length;
} PaulaVoice;

struct XtrAmigaPaula {
    struct MsgPort *port;
    struct IOAudio *device;
    struct IOAudio control;
    PaulaVoice voice[CHANNELS];
    const uint8_t *module;
    uint8_t *module_samples;
    unsigned module_start, module_bytes;
    unsigned channels;
    bool opened;
    XtrAmigaAudioStats stats;
};

static void replies(XtrAmigaPaula *paula)
{
    struct Message *message;
    while ((message = GetMsg(paula->port))) {
        Write *write = (Write *)message;
        write->pending = false;
        const BYTE error = write->io.ioa_Request.io_Error;
        if (error && !(write->cancelled && error == IOERR_ABORTED)) ++paula->stats.errors;
    }
}

static bool command(XtrAmigaPaula *paula, unsigned channels, UWORD cmd, UBYTE flags,
                    unsigned period, unsigned volume)
{
    struct IOAudio *io = &paula->control;
    io->ioa_Request.io_Unit = (struct Unit *)(uintptr_t)channels;
    io->ioa_Request.io_Command = cmd;
    io->ioa_Request.io_Flags = IOF_QUICK | flags;
    io->ioa_Request.io_Error = 0;
    io->ioa_Period = (UWORD)period;
    io->ioa_Volume = (UWORD)volume;
    BeginIO((struct IORequest *)io);
    if (io->ioa_Request.io_Error) ++paula->stats.errors;
    return io->ioa_Request.io_Error == 0;
}

static void cancel(XtrAmigaPaula *paula, Write *write)
{
    if (!write->pending) return;
    write->cancelled = true;
    AbortIO((struct IORequest *)&write->io);
    while (write->pending) {
        WaitPort(paula->port);
        replies(paula);
    }
}

static void silence(XtrAmigaPaula *paula, PaulaVoice *voice)
{
    /* Cancel queued loops first so aborting the attack cannot start one. */
    cancel(paula, &voice->write[voice->loop_slot == FIRST_LOOP ? SECOND_LOOP : FIRST_LOOP]);
    cancel(paula, &voice->write[voice->loop_slot == FIRST_LOOP ? FIRST_LOOP : SECOND_LOOP]);
    cancel(paula, &voice->write[ATTACK]);
    voice->owner = SILENT;
    voice->loop_length = 0;
}

void xtr_amiga_paula_close(XtrAmigaPaula *paula)
{
    if (!paula) return;
    if (paula->opened) {
        replies(paula);
        for (unsigned i = 0; i < CHANNELS; ++i) silence(paula, &paula->voice[i]);
        command(paula, paula->channels, ADCMD_FREE, 0, 0, 0);
        CloseDevice((struct IORequest *)paula->device);
    }
    for (unsigned i = 0; i < CHANNELS; ++i) {
        PaulaVoice *voice = &paula->voice[i];
        if (voice->effect) FreeMem(voice->effect, voice->effect_capacity);
    }
    if (paula->module_samples) FreeMem(paula->module_samples, paula->module_bytes);
    if (paula->device) DeleteIORequest(paula->device);
    if (paula->port) DeleteMsgPort(paula->port);
    free(paula);
}

XtrAmigaPaula *xtr_amiga_paula_open(void)
{
    XtrAmigaPaula *paula = calloc(1, sizeof *paula);
    if (!paula) return NULL;
    paula->port = CreateMsgPort();
    if (paula->port) paula->device = CreateIORequest(paula->port, sizeof *paula->device);
    if (paula->device) {
        UBYTE channels = 15;
        paula->device->ioa_Data = &channels;
        paula->device->ioa_Length = 1;
        paula->device->ioa_Request.io_Flags = ADIOF_NOWAIT;
        paula->opened = OpenDevice(AUDIONAME, 0, (struct IORequest *)paula->device, 0) == 0;
    }
    if (!paula->opened) {
        xtr_amiga_paula_close(paula);
        return NULL;
    }
    paula->channels = (unsigned)(uintptr_t)paula->device->ioa_Request.io_Unit;
    paula->device->ioa_Data = NULL;
    paula->control = *paula->device;
    for (unsigned i = 0; i < CHANNELS; ++i) {
        for (unsigned j = 0; j < REQUESTS; ++j) {
            struct IOAudio *io = &paula->voice[i].write[j].io;
            *io = *paula->device;
            io->ioa_Request.io_Unit = (struct Unit *)(uintptr_t)(1u << i);
        }
    }
    return paula;
}

static void start_write(XtrAmigaPaula *paula, PaulaVoice *voice, unsigned slot,
                         uint8_t *data, unsigned bytes, bool loop, bool attack)
{
    Write *write = &voice->write[slot];
    struct IOAudio *io = &write->io;
    if (!bytes) return;
    io->ioa_Request.io_Command = CMD_WRITE;
    io->ioa_Request.io_Flags = attack ? ADIOF_PERVOL : 0;
    io->ioa_Request.io_Error = 0;
    io->ioa_Data = data;
    io->ioa_Length = bytes;
    io->ioa_Cycles = loop ? 0 : 1;
    io->ioa_Period = (UWORD)voice->period;
    io->ioa_Volume = (UWORD)voice->volume;
    write->pending = true;
    write->cancelled = false;
    BeginIO((struct IORequest *)io);
    ++paula->stats.submitted;
}

static unsigned voice_mask(const PaulaVoice *voice)
{
    return (unsigned)(uintptr_t)voice->write[ATTACK].io.ioa_Request.io_Unit;
}

static void set_levels(XtrAmigaPaula *paula, PaulaVoice *voice, unsigned period, unsigned volume)
{
    if (period == voice->period && volume == voice->volume) return;
    voice->period = period;
    voice->volume = volume;
    command(paula, voice_mask(voice), ADCMD_PERVOL, 0, period, volume);
}

static void play_effect(XtrAmigaPaula *paula, PaulaVoice *voice, const XtrPcmVoice *effect, XtrPcmControl control)
{
    if (!effect->size || !control.period) {
        if (voice->owner != SILENT) silence(paula, voice);
        return;
    }
    if (voice->owner != EFFECT || voice->generation != effect->generation) {
        silence(paula, voice);
        voice->owner = EFFECT;
        voice->generation = effect->generation;
        if (voice->effect_capacity < effect->size) {
            uint8_t *buffer = AllocMem(effect->size, MEMF_CHIP);
            if (!buffer) { ++paula->stats.errors; return; }
            if (voice->effect) FreeMem(voice->effect, voice->effect_capacity);
            voice->effect = buffer;
            voice->effect_capacity = effect->size;
        }
        memcpy(voice->effect, effect->sample, effect->size);
        voice->period = control.period;
        voice->volume = effect->gain;
        voice->loop_length = control.loop ? effect->size : 0;
        start_write(paula, voice, ATTACK, voice->effect, effect->size, control.loop, true);
    } else {
        if (voice->loop_length && !control.loop) {
            command(paula, voice_mask(voice), ADCMD_FINISH, ADIOF_SYNCCYCLE, 0, 0);
            voice->loop_length = 0;
        }
        if (voice->write[ATTACK].pending) set_levels(paula, voice, control.period, effect->gain);
    }
}

static void load_module(XtrAmigaPaula *paula, const XtrMusic *music)
{
    if (paula->module == music->module) return;
    for (unsigned i = 0; i < CHANNELS; ++i)
        if (paula->voice[i].owner == MUSIC) silence(paula, &paula->voice[i]);
    if (paula->module_samples) FreeMem(paula->module_samples, paula->module_bytes);
    paula->module = music->module;
    paula->module_samples = NULL;
    if (!paula->module) return;
    paula->module_start = (unsigned)music->sample[1].offset;
    paula->module_bytes = (unsigned)music->sample[31].offset + music->sample[31].length - paula->module_start;
    if (!paula->module_bytes) return;
    paula->module_samples = AllocMem(paula->module_bytes, MEMF_CHIP);
    if (paula->module_samples) memcpy(paula->module_samples, paula->module + paula->module_start, paula->module_bytes);
    else ++paula->stats.errors;
}

static uint8_t *music_sample(const XtrAmigaPaula *paula, unsigned offset)
{
    return paula->module_samples + (offset - paula->module_start);
}

static void set_music_loop(XtrAmigaPaula *paula, PaulaVoice *voice, const XtrMusicVoice *note)
{
    unsigned slot = voice->loop_slot;
    if (voice->write[slot].pending) {
        if (command(paula, voice_mask(voice), CMD_READ, 0, 0, 0) &&
            paula->control.ioa_Data == (UBYTE *)&voice->write[slot].io) {
            command(paula, voice_mask(voice), ADCMD_FINISH, ADIOF_SYNCCYCLE, 0, 0);
            slot = slot == FIRST_LOOP ? SECOND_LOOP : FIRST_LOOP;
            cancel(paula, &voice->write[slot]);
        } else cancel(paula, &voice->write[slot]);
    }
    voice->loop_slot = slot;
    voice->loop_start = note->reload_start;
    voice->loop_length = note->reload_length;
    if (note->reload_length)
        start_write(paula, voice, slot, music_sample(paula, note->reload_start), note->reload_length, true, false);
}

static void play_music(XtrAmigaPaula *paula, PaulaVoice *voice, const XtrMusicVoice *note)
{
    if (!note->playing_length || !note->output_period || !paula->module_samples) {
        if (voice->owner != SILENT) silence(paula, voice);
        return;
    }
    if (voice->owner != MUSIC || voice->generation != note->generation) {
        silence(paula, voice);
        voice->owner = MUSIC;
        voice->generation = note->generation;
        voice->period = note->output_period;
        voice->volume = note->volume;
        voice->loop_slot = FIRST_LOOP;
        start_write(paula, voice, ATTACK, music_sample(paula, note->playing_start), note->playing_length, false, true);
        set_music_loop(paula, voice, note);
    } else if (voice->write[ATTACK].pending || voice->write[FIRST_LOOP].pending || voice->write[SECOND_LOOP].pending) {
        set_levels(paula, voice, note->output_period, note->volume);
        if (note->reload_length != voice->loop_length ||
            (note->reload_length && note->reload_start != voice->loop_start))
            set_music_loop(paula, voice, note);
    }
}

void xtr_amiga_paula_field(XtrAmigaPaula *paula, XtrGame *game)
{
    replies(paula);
    XtrMusic *music = game->racing ? &game->music : &game->front.theme.player;
    xtr_music_advance_field(music);
    load_module(paula, music);
    for (unsigned i = 0; i < CHANNELS; ++i) {
        PaulaVoice *voice = &paula->voice[i];
        if (music->playing && !(music->muted & (1u << i))) {
            play_music(paula, voice, &music->voice[i]);
        } else if (game->racing) {
            const unsigned effect = CHANNELS - 1 - i;
            play_effect(paula, voice, &game->audio.voice[effect], xtr_race_audio_control(&game->storage, effect));
        } else if (voice->owner != SILENT) silence(paula, voice);
    }
}

XtrAmigaAudioStats xtr_amiga_paula_stats(const XtrAmigaPaula *paula)
{
    return paula->stats;
}
