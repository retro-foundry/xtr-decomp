#include "race_audio.h"
#include "pcm_mix.h"

#include <stdlib.h>
#include <string.h>

enum {
    CARS = 0x9202ac, CUE = 0x9202b0, RECORDS = 0x9202d2, MAILBOX_SLOTS = 0x9202e2,
    COMMITS = 0x9202f2, FREE = 0x9202fa, PENDING = 0x9202fc, COMMIT = 0x9202fe,
    UPDATE_REQUEST = 0x920301, BANK = 0x920304, LOCAL_CARS = 0x8e141c,
    CAR_STRIDE = 0xe2,
};

typedef struct {
    XtrNativeStorage *storage;
    XtrRaceAudioResult status;
} AudioData;

static uint32_t slot(unsigned voice) { return XTR_SOUND_MAILBOX + voice * 16u; }

/* Audio state is ordinary big-endian data, including the two words in the
 * voice mailbox. There are no device registers behind these addresses. */
static uint8_t *access(AudioData *data, uint32_t address, unsigned size)
{
    if (data->status.error) return NULL;
    uint8_t *p = size > 1 && (address & 1) ? NULL : xtr_storage_write_span(data->storage, address, size);
    if (!p) data->status = (XtrRaceAudioResult){"invalid XTR sound record address", address};
    return p;
}

static uint8_t read8(AudioData *data, uint32_t address)
{
    const uint8_t *p = access(data, address, 1);
    return p ? p[0] : 0;
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint16_t read16(AudioData *data, uint32_t address)
{
    const uint8_t *p = access(data, address, 2);
    return p ? word(p) : 0;
}

static uint32_t read32(AudioData *data, uint32_t address)
{
    const uint32_t hi = read16(data, address);
    return hi << 16 | read16(data, address + 2);
}

static void write8(AudioData *data, uint32_t address, uint8_t value)
{
    uint8_t *p = access(data, address, 1);
    if (p) p[0] = value;
}

static void write16(AudioData *data, uint32_t address, uint16_t value)
{
    uint8_t *p = access(data, address, 2);
    if (p) {
        p[0] = (uint8_t)(value >> 8);
        p[1] = (uint8_t)value;
    }
}

static void write32(AudioData *data, uint32_t address, uint32_t value)
{
    write16(data, address, (uint16_t)(value >> 16));
    write16(data, address + 2, (uint16_t)value);
}

void xtr_race_audio_reset(XtrRaceAudio *audio)
{
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) audio->voice[i].size = 0;
}

void xtr_race_audio_destroy(XtrRaceAudio *audio)
{
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) free(audio->voice[i].sample);
    *audio = (XtrRaceAudio){0};
}

void xtr_race_audio_relinquish(XtrRaceAudio *audio, unsigned physical_voices)
{
    /* The scheduler lists physical voices 3, 2, 1, 0. */
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i)
        if (physical_voices & (1u << (XTR_SFX_CHANNELS - 1 - i))) audio->voice[i].size = 0;
}

XtrRaceAudioResult xtr_race_audio_install(XtrRaceAudio *audio, XtrNativeStorage *storage)
{
    xtr_race_audio_reset(audio);
    AudioData data = {.storage = storage};
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) {
        write32(&data, MAILBOX_SLOTS + 4 * i, slot(i));
        write16(&data, slot(i) + 4, 0);
        write16(&data, slot(i) + 6, 0);
    }
    return data.status;
}

static bool read_descriptor(void *context, uint32_t address, XtrSfxSample *sample)
{
    AudioData data = {.storage = context};
    *sample = (XtrSfxSample){
        .words = read16(&data, address + 4),
        .period = read16(&data, address + 8),
        .flags = read8(&data, address + 10),
    };
    return !data.status.error;
}

XtrRaceAudioResult xtr_race_audio_schedule(XtrRaceAudio *audio, XtrNativeStorage *storage)
{
    AudioData data = {.storage = storage};
    const uint32_t cars = read32(&data, CARS);
    XtrSfxFrame frame = {
        .bank = read32(&data, BANK),
        .local_cars = read16(&data, LOCAL_CARS),
        .global_cue = read8(&data, CUE),
        .pending_mask = read16(&data, PENDING),
        .pending_commit = read16(&data, COMMIT),
    };
    uint32_t records[XTR_SFX_CHANNELS];
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) {
        const uint32_t car = cars + i * CAR_STRIDE, record = read32(&data, RECORDS + 4 * i);
        records[i] = record;
        frame.car[i] = (XtrSfxCar) {
            .speed = (int16_t)read16(&data, car + 0x64),
            .engine_level = (int16_t)read16(&data, car + 0x6a),
            .mode = (int16_t)read16(&data, car + 4),
            .motion_state = (int16_t)read16(&data, car + 0x78),
            .cue = read8(&data, car + 0xb4),
            .stop = read8(&data, car + 0xb5),
        };
        frame.voice[i] = (XtrSfxVoice) {
            .sample = read32(&data, record + 2),
            .ticks = read16(&data, record + 6),
            .period = read16(&data, slot(i) + 6),
            .flags = read8(&data, record),
            .owner = read8(&data, record + 1),
        };
        frame.channel_commit[i] = read16(&data, COMMITS + 2 * i);
    }
    if (data.status.error) return data.status;
    if (!xtr_sfx_field(&frame, read_descriptor, storage))
        return (XtrRaceAudioResult){"invalid XTR sound scheduler state", frame.bank};

    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) {
        const uint32_t car = cars + i * CAR_STRIDE, record = records[i];
        const XtrSfxVoice voice = frame.voice[i];
        write8(&data, car + 0xb4, frame.car[i].cue);
        write8(&data, car + 0xb5, frame.car[i].stop);
        write8(&data, record, voice.flags);
        write8(&data, record + 1, voice.owner);
        write32(&data, record + 2, voice.sample);
        write16(&data, record + 6, voice.ticks);
        write16(&data, slot(i) + 6, voice.period);
        if (voice.silence_after_sample) write16(&data, slot(i) + 4, 1);
    }
    write8(&data, CUE, frame.global_cue);
    write16(&data, FREE, frame.free_mask);
    write16(&data, PENDING, frame.pending_mask);
    write16(&data, COMMIT, frame.pending_commit);
    return data.status.error ? data.status : xtr_race_audio_commit(audio, storage);
}

XtrRaceAudioResult xtr_race_audio_commit(XtrRaceAudio *audio, XtrNativeStorage *storage)
{
    AudioData data = {.storage = storage};
    if (!read16(&data, COMMIT)) return data.status;
    const uint16_t pending = read16(&data, PENDING);
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) {
        if (!(pending & (1u << i))) continue;
        const uint32_t channel = read32(&data, RECORDS + 4 * i);
        const uint32_t sample = read32(&data, channel + 2);
        const uint32_t address = read32(&data, sample);
        const uint16_t words = read16(&data, sample + 4);
        const uint16_t gain = read16(&data, sample + 6), period = read16(&data, sample + 8);
        const bool once = (read8(&data, channel) & 8) != 0;
        if (data.status.error) return data.status;
        XtrPcmVoice *voice = &audio->voice[i];
        const uint32_t size = words * 2u;
        if (size > voice->capacity) {
            uint32_t capacity = voice->capacity * 2u;
            if (capacity < size) capacity = size;
            uint8_t *buffer = realloc(voice->sample, capacity);
            if (!buffer) return (XtrRaceAudioResult){"couldn't allocate an XTR sample buffer", address};
            voice->sample = buffer;
            voice->capacity = capacity;
        }
        for (uint32_t pos = 0; pos < size;) {
            const uint32_t offset = address + pos;
            uint32_t chunk = XTR_DATA_PAGE - (offset & (XTR_DATA_PAGE - 1u));
            if (chunk > size - pos) chunk = size - pos;
            const uint8_t *bytes = xtr_storage_read_span(storage, offset, chunk);
            if (!bytes) return (XtrRaceAudioResult){"invalid XTR sound sample data", offset};
            memcpy(voice->sample + pos, bytes, chunk);
            pos += chunk;
        }
        voice->size = size;
        voice->gain = gain < 64 ? gain : 64;
        voice->phase = 0;
        ++voice->generation;
        /* Retiring engines and one-shots use a one-word silence loop. */
        write16(&data, slot(i) + 4, once ? 1 : words);
        write16(&data, slot(i) + 6, period);
    }
    write16(&data, PENDING, 0);
    write16(&data, COMMIT, 0);
    write8(&data, UPDATE_REQUEST, 0);
    return data.status;
}

XtrPcmControl xtr_race_audio_control(const XtrNativeStorage *storage, unsigned voice)
{
    const uint8_t *control = xtr_storage_read_span(storage, slot(voice) + 4, 4);
    return control ? (XtrPcmControl){word(control + 2), word(control) > 1} : (XtrPcmControl){0};
}

void xtr_race_audio_mix(XtrRaceAudio *audio, const XtrNativeStorage *storage, bool playing,
                        int16_t output[XTR_RACE_PCM_SAMPLES])
{
    memset(output, 0, XTR_RACE_PCM_SAMPLES * sizeof(*output));
    if (!playing) return;
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i) {
        XtrPcmVoice *voice = &audio->voice[i];
        if (!voice->size) continue;
        const XtrPcmControl control = xtr_race_audio_control(storage, i);
        if (!control.period) continue;
        const uint64_t step = ((UINT64_C(3546895) << 32) / XTR_RACE_PCM_RATE) / control.period;
        const uint32_t size = voice->size;
        const uint8_t *samples = voice->sample;
        const int gain = (int)voice->gain * 2;
        uint64_t phase = voice->phase;
        const unsigned side = i == 1 || i == 2;
        const unsigned frames = XTR_RACE_PCM_SAMPLES / 2;
        for (unsigned frame = 0; frame < frames;) {
            frame += xtr_pcm_mix_span(samples, size, output + frame * 2 + side,
                                      frames - frame, gain, step, &phase);
            uint32_t sample = (uint32_t)(phase >> 32);
            if (sample >= size) {
                if (!control.loop) {
                    voice->size = 0;
                    break;
                }
                sample -= size;
                if (sample >= size) sample %= size;
                phase = (uint64_t)sample << 32 | (uint32_t)phase;
            }
        }
        voice->phase = phase;
    }
}
