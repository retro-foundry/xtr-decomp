#include "amiga_audio.h"
#include "amiga_paula.h"

#include <exec/types.h>
#include <devices/ahi.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

enum { PACKET_FIELDS = 3, PACKET_SAMPLES = PACKET_FIELDS * XTR_RACE_PCM_SAMPLES, AUDIO_QUEUE = 4 };

struct XtrAmigaAudio {
    XtrAmigaPaula *paula;
    struct MsgPort *port;
    struct AHIRequest *request[2];
    int16_t buffers[AUDIO_QUEUE + 2][PACKET_SAMPLES], music[XTR_RACE_PCM_SAMPLES];
    int16_t *packet[2], *queue[AUDIO_QUEUE];
    unsigned next, fields, head, queued;
    bool pending[2], opened;
    XtrAmigaAudioStats stats;
};

void xtr_amiga_audio_close(XtrAmigaAudio *audio)
{
    if (!audio) return;
    if (audio->paula) xtr_amiga_paula_close(audio->paula);
    for (unsigned n = 0; n < 2; ++n) {
        const unsigned i = audio->next ^ 1u ^ n;
        struct IORequest *io = (struct IORequest *)audio->request[i];
        if (!audio->pending[i]) continue;
        if (!CheckIO(io)) AbortIO(io);
        WaitIO(io);
    }
    if (audio->opened) CloseDevice((struct IORequest *)audio->request[0]);
    for (unsigned i = 0; i < 2; ++i)
        if (audio->request[i]) DeleteIORequest(audio->request[i]);
    if (audio->port) DeleteMsgPort(audio->port);
    free(audio);
}

XtrAmigaAudio *xtr_amiga_audio_open(void)
{
    XtrAmigaAudio *audio = calloc(1, sizeof *audio);
    if (!audio) return NULL;
    audio->paula = xtr_amiga_paula_open();
    if (audio->paula) return audio;
    for (unsigned i = 0; i < 2; ++i) audio->packet[i] = audio->buffers[i];
    for (unsigned i = 0; i < AUDIO_QUEUE; ++i) audio->queue[i] = audio->buffers[2 + i];
    audio->port = CreateMsgPort();
    if (audio->port) {
        for (unsigned i = 0; i < 2; ++i) {
            audio->request[i] = CreateIORequest(audio->port, sizeof *audio->request[i]);
            if (!audio->request[i]) {
                xtr_amiga_audio_close(audio);
                return NULL;
            }
        }
        audio->request[0]->ahir_Version = 4;
        audio->opened = OpenDevice(AHINAME, 0, (struct IORequest *)audio->request[0], 0) == 0;
    }
    if (!audio->opened) {
        xtr_amiga_audio_close(audio);
        return NULL;
    }
    audio->request[1]->ahir_Std.io_Device = audio->request[0]->ahir_Std.io_Device;
    audio->request[1]->ahir_Std.io_Unit = audio->request[0]->ahir_Std.io_Unit;
    audio->request[1]->ahir_Version = audio->request[0]->ahir_Version;
    return audio;
}

static bool send_packet(XtrAmigaAudio *audio, int16_t **data)
{
    const unsigned slot = audio->next, previous = slot ^ 1u;
    struct AHIRequest *request = audio->request[slot];
    struct IORequest *io = (struct IORequest *)request;
    if (audio->pending[slot]) {
        if (!CheckIO(io)) return false;
        if (WaitIO(io) != 0) ++audio->stats.errors;
    }
    const bool linked = audio->pending[previous] && !CheckIO((struct IORequest *)audio->request[previous]);
    if (audio->stats.submitted && !linked) ++audio->stats.underruns;
    const unsigned bytes = sizeof audio->buffers[0];
    if (data) {
        /* Return the completed request's buffer to the producer. AHI owns
           the submitted buffer until this request completes again. */
        int16_t *reusable = audio->packet[slot];
        audio->packet[slot] = *data;
        *data = reusable;
    } else memset(audio->packet[slot], 0, bytes);
    request->ahir_Std.io_Command = CMD_WRITE;
    request->ahir_Std.io_Flags = 0;
    request->ahir_Std.io_Error = 0;
    request->ahir_Std.io_Data = audio->packet[slot];
    request->ahir_Std.io_Length = bytes;
    request->ahir_Std.io_Offset = 0;
    request->ahir_Type = AHIST_S16S;
    request->ahir_Frequency = XTR_RACE_PCM_RATE;
    request->ahir_Volume = 0x10000;
    request->ahir_Position = 0x8000;
    request->ahir_Link = linked ? audio->request[previous] : NULL;
    SendIO(io);
    audio->pending[slot] = true;
    audio->next ^= 1u;
    ++audio->stats.submitted;
    return true;
}

static void send_ready(XtrAmigaAudio *audio)
{
    while (audio->queued && send_packet(audio, &audio->queue[audio->head])) {
        audio->head = (audio->head + 1) % AUDIO_QUEUE;
        --audio->queued;
    }
}

static void add_music(int16_t *field, const int16_t *music)
{
#if defined(__GNUC__) && defined(__m68k__)
    unsigned remaining = XTR_RACE_PCM_SAMPLES - 1;
    int16_t sample;
    __asm__ volatile (
        "1:\n\t"
        "move.w (%[music])+,%[sample]\n\t"
        "add.w (%[field]),%[sample]\n\t"
        "bvc.s 3f\n\t"
        "bpl.s 2f\n\t"
        "move.w #32767,%[sample]\n\t"
        "bra.s 3f\n"
        "2:\n\t"
        "move.w #-32768,%[sample]\n"
        "3:\n\t"
        "move.w %[sample],(%[field])+\n\t"
        "dbra %[remaining],1b"
        : [field] "+&a" (field), [music] "+&a" (music), [remaining] "+&d" (remaining), [sample] "=&d" (sample)
        : : "cc", "memory");
#else
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) {
        const int32_t value = (int32_t)field[i] + music[i];
        field[i] = (int16_t)(value > INT16_MAX ? INT16_MAX : value < INT16_MIN ? INT16_MIN : value);
    }
#endif
}

void xtr_amiga_audio_field(XtrAmigaAudio *audio, XtrGame *game)
{
    if (audio->paula) {
        xtr_amiga_paula_field(audio->paula, game);
        return;
    }
    /* AHI accepts the playing request and its linked successor. Keep any
       additional packets on our side until a device request completes. */
    send_ready(audio);
    if (audio->fields == 0 && audio->queued == AUDIO_QUEUE) {
        /* Keep one packet reserved for the producer until all its fields are
           mixed. When running far ahead, discard the oldest pending audio. */
        audio->head = (audio->head + 1) % AUDIO_QUEUE;
        --audio->queued;
        ++audio->stats.dropped;
    }
    const unsigned tail = (audio->head + audio->queued) % AUDIO_QUEUE;
    int16_t *field = audio->queue[tail] + audio->fields * XTR_RACE_PCM_SAMPLES;
    if (game->racing) {
        xtr_game_mix_effects(game, field);
        if (game->music.playing) {
            xtr_game_mix_music(game, audio->music);
            add_music(field, audio->music);
        }
    } else {
        xtr_game_mix_music(game, field);
    }
    if (++audio->fields == PACKET_FIELDS) {
        audio->fields = 0;
        ++audio->queued;
        if (!audio->stats.submitted) send_packet(audio, NULL);
        send_ready(audio);
    }
}

XtrAmigaAudioStats xtr_amiga_audio_stats(const XtrAmigaAudio *audio)
{
    if (audio && audio->paula) return xtr_amiga_paula_stats(audio->paula);
    return audio ? audio->stats : (XtrAmigaAudioStats){0};
}

const char *xtr_amiga_audio_name(const XtrAmigaAudio *audio)
{
    return audio ? (audio->paula ? "Paula" : "AHI") : "Audio disabled";
}
