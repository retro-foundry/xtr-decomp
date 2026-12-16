#include "race_audio.h"
#include "pcm_mix.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "race_audio.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)

static void put_word(XtrNativeStorage *storage, uint32_t at, uint16_t value)
{
    const uint8_t bytes[] = {(uint8_t)(value >> 8), (uint8_t)value};
    CHECK(xtr_storage_load(storage, at, bytes, sizeof(bytes)));
}

static void put_long(XtrNativeStorage *storage, uint32_t at, uint32_t value)
{
    put_word(storage, at, (uint16_t)(value >> 16));
    put_word(storage, at + 2, (uint16_t)value);
}

static uint16_t read_word(XtrNativeStorage *storage, uint32_t at)
{
    const uint8_t *p = xtr_storage_read_span(storage, at, 2);
    CHECK(p);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

enum { RECORDS = 0x9202d2, SLOTS = 0x9202e2, PENDING = 0x9202fc, COMMIT = 0x9202fe };

static void cue(XtrNativeStorage *storage, unsigned voice, uint32_t sample_at, uint16_t gain, uint8_t flags)
{
    const uint32_t record = 0x2000 + voice * 16, descriptor = 0x5000 + voice * 16;
    put_long(storage, RECORDS + voice * 4, record);
    put_word(storage, record, (uint16_t)flags << 8);
    put_long(storage, record + 2, descriptor);
    put_long(storage, descriptor, sample_at);
    put_word(storage, descriptor + 4, 2);
    put_word(storage, descriptor + 6, gain);
    put_word(storage, descriptor + 8, 1); /* Period 1 traverses more than four bytes per output frame. */
}

static void check_pcm_span(void)
{
    const uint8_t source[] = {128, 13, 255, 0, 127};
    const uint64_t increments[] = {1, UINT64_C(0x40000000), UINT64_C(0xffffffff), UINT64_C(0x140000000)};
    for (unsigned i = 0; i < sizeof increments / sizeof *increments; ++i) {
        for (size_t limit = 0; limit < 24; ++limit) {
            int16_t mixed[48], expected[48];
            for (unsigned j = 0; j < 48; ++j) mixed[j] = expected[j] = -16384;
            uint64_t position = UINT64_C(0x1fffffff0), phase = position;
            size_t count = 0;
            while (count < limit && (position >> 32) < sizeof source) {
                expected[2 * count + 1] += (int8_t)source[position >> 32] * 128;
                position += increments[i];
                ++count;
            }
            CHECK(xtr_pcm_mix_span(source, sizeof source, mixed + 1, limit, 128, increments[i], &phase) == count);
            CHECK(phase == position && !memcmp(mixed, expected, sizeof mixed));
        }
    }
}

int main(void)
{
    check_pcm_span();
    XtrNativeStorage storage;
    CHECK(xtr_storage_create(&storage));
    XtrRaceAudio audio = {0};
    CHECK(!xtr_race_audio_install(&audio, &storage).error);
    for (unsigned v = 0; v < 4; ++v) {
        CHECK(read_word(&storage, SLOTS + v * 4) == (XTR_SOUND_MAILBOX >> 16));
        CHECK(read_word(&storage, SLOTS + v * 4 + 2) == (XTR_SOUND_MAILBOX & 0xffff) + 16 * v);
        CHECK(!read_word(&storage, XTR_SOUND_MAILBOX + v * 16 + 6));
    }

    const uint8_t negative[4] = {128, 128, 128, 128}, right[4] = {64, 64, 64, 64}, left[4] = {32, 32, 32, 32};
    const uint32_t seam = XTR_LOW_END - 2;
    CHECK(xtr_storage_load(&storage, seam, negative, 4));
    CHECK(xtr_storage_load(&storage, 0x9000, right, 4));
    CHECK(xtr_storage_load(&storage, 0xa000, left, 4));
    cue(&storage, 0, seam, 65, 8); /* One-shot with volume clipped to 64. */
    cue(&storage, 1, 0x9000, 16, 0);
    cue(&storage, 2, 0x9000, 4, 0);
    cue(&storage, 3, 0xa000, 4, 0);
    put_word(&storage, PENDING, 15);
    put_word(&storage, COMMIT, 1);
    CHECK(!xtr_race_audio_commit(&audio, &storage).error);
    CHECK(!read_word(&storage, COMMIT) && !read_word(&storage, PENDING));
    CHECK(audio.voice[0].size == 4 && audio.voice[0].gain == 64);
    CHECK(read_word(&storage, XTR_SOUND_MAILBOX + 4) == 1);
    int16_t output[XTR_RACE_PCM_SAMPLES];
    xtr_race_audio_mix(&audio, &storage, false, output);
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) CHECK(output[i] == 0);
    CHECK(audio.voice[0].phase == 0);
    xtr_race_audio_mix(&audio, &storage, true, output);
    CHECK(output[0] == -16384 + 256 && output[1] == 2560);
    CHECK(audio.voice[0].size == 0 && audio.voice[1].size == 4);
    for (unsigned i = 2; i < XTR_RACE_PCM_SAMPLES; i += 2)
        CHECK(output[i] == 256 && output[i + 1] == 2560);

    xtr_race_audio_relinquish(&audio, 3);
    CHECK(audio.voice[2].size == 0 && audio.voice[3].size == 0);
    CHECK(audio.voice[1].size == 4);
    put_word(&storage, XTR_SOUND_MAILBOX + 16 + 6, 0);
    const uint64_t prior = audio.voice[1].phase;
    xtr_race_audio_mix(&audio, &storage, true, output);
    for (unsigned i = 0; i < XTR_RACE_PCM_SAMPLES; ++i) CHECK(output[i] == 0);
    CHECK(audio.voice[1].phase == prior);

    uint8_t *buffer = audio.voice[1].sample;
    xtr_race_audio_reset(&audio);
    CHECK(audio.voice[1].size == 0 && audio.voice[1].sample == buffer);
    cue(&storage, 0, XTR_STORAGE_END, 8, 0);
    put_word(&storage, PENDING, 1);
    put_word(&storage, COMMIT, 1);
    const XtrRaceAudioResult bad = xtr_race_audio_commit(&audio, &storage);
    CHECK(bad.error && strcmp(bad.error, "invalid XTR sound sample data") == 0 && bad.address == XTR_STORAGE_END);
    xtr_race_audio_destroy(&audio);
    xtr_storage_destroy(&storage);
    puts("PCM pan, one-shot, loop, pause, buffer reuse and sample bounds passed");
    return EXIT_SUCCESS;
}
