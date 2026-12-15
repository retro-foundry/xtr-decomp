#include "amiga_audio.h"

#include <exec/types.h>
#include <devices/ahi.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

enum { PACKET_FIELDS = 3, PACKET_SAMPLES = PACKET_FIELDS * XTR_RACE_PCM_SAMPLES, AUDIO_QUEUE = 4 };

struct XtrAmigaAudio {
    struct MsgPort *port;
    struct AHIRequest *request[2];
    int16_t packet[2][PACKET_SAMPLES], queue[AUDIO_QUEUE][PACKET_SAMPLES], music[XTR_RACE_PCM_SAMPLES];
    unsigned next, fields, head, queued;
    bool pending[2], opened;
    XtrAmigaAudioStats stats;
};

void xtr_amiga_audio_close(XtrAmigaAudio *audio)
{
    if (!audio) return;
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

static bool send_packet(XtrAmigaAudio *audio, const int16_t *data)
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
    const unsigned bytes = sizeof audio->packet[slot];
    if (data) memcpy(audio->packet[slot], data, bytes);
    else memset(audio->packet[slot], 0, bytes);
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
    while (audio->queued && send_packet(audio, audio->queue[audio->head])) {
        audio->head = (audio->head + 1) % AUDIO_QUEUE;
        --audio->queued;
    }
}

void xtr_amiga_audio_field(XtrAmigaAudio *audio, XtrGame *game)
{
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
    xtr_game_mix_effects(game, field);
    xtr_game_mix_music(game, audio->music);
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) {
        const int32_t value = (int32_t)field[i] + audio->music[i];
        field[i] = (int16_t)(value > INT16_MAX ? INT16_MAX : value < INT16_MIN ? INT16_MIN : value);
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
    return audio ? audio->stats : (XtrAmigaAudioStats){0};
}
