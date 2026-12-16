#include "tracker.h"
#include "pcm_mix.h"

#include <string.h>

enum {
    MOD_HEADERS = 20, MOD_HEADER_SIZE = 30, MOD_LENGTH = 950,
    MOD_ORDERS = 952, MOD_SIGNATURE = 1080, MOD_PATTERNS = 1084,
    PATTERN_BYTES = 1024, ROW_BYTES = 16,
    TIMER_NUMERATOR = 1773447, PAL_TIMER_RATE = 709379, PAL_PCM_RATE = 3546895
};

// Finetune and vibrato tables from the FrontEnd player at $87547e/$87545e.
static const uint16_t periods[16][36] = {
    {856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453, 428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226, 214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113},
    {850, 802, 757, 715, 674, 637, 601, 567, 535, 505, 477, 450, 425, 401, 379, 357, 337, 318, 300, 284, 268, 253, 239, 225, 213, 201, 189, 179, 169, 159, 150, 142, 134, 126, 119, 113},
    {844, 796, 752, 709, 670, 632, 597, 563, 532, 502, 474, 447, 422, 398, 376, 355, 335, 316, 298, 282, 266, 251, 237, 224, 211, 199, 188, 177, 167, 158, 149, 141, 133, 125, 118, 112},
    {838, 791, 746, 704, 665, 628, 592, 559, 528, 498, 470, 444, 419, 395, 373, 352, 332, 314, 296, 280, 264, 249, 235, 222, 209, 198, 187, 176, 166, 157, 148, 140, 132, 125, 118, 111},
    {832, 785, 741, 699, 660, 623, 588, 555, 524, 495, 467, 441, 416, 392, 370, 350, 330, 312, 294, 278, 262, 247, 233, 220, 208, 196, 185, 175, 165, 156, 147, 139, 131, 124, 117, 110},
    {826, 779, 736, 694, 655, 619, 584, 551, 520, 491, 463, 437, 413, 390, 368, 347, 328, 309, 292, 276, 260, 245, 232, 219, 206, 195, 184, 174, 164, 155, 146, 138, 130, 123, 116, 109},
    {820, 774, 730, 689, 651, 614, 580, 547, 516, 487, 460, 434, 410, 387, 365, 345, 325, 307, 290, 274, 258, 244, 230, 217, 205, 193, 183, 172, 163, 154, 145, 137, 129, 122, 115, 109},
    {814, 768, 725, 684, 646, 610, 575, 543, 513, 484, 457, 431, 407, 384, 363, 342, 323, 305, 288, 272, 256, 242, 228, 216, 204, 192, 181, 171, 161, 152, 144, 136, 128, 121, 114, 108},
    {907, 856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453, 428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226, 214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120},
    {900, 850, 802, 757, 715, 675, 636, 601, 567, 535, 505, 477, 450, 425, 401, 379, 357, 337, 318, 300, 284, 268, 253, 238, 225, 212, 200, 189, 179, 169, 159, 150, 142, 134, 126, 119},
    {894, 844, 796, 752, 709, 670, 632, 597, 563, 532, 502, 474, 447, 422, 398, 376, 355, 335, 316, 298, 282, 266, 251, 237, 223, 211, 199, 188, 177, 167, 158, 149, 141, 133, 125, 118},
    {887, 838, 791, 746, 704, 665, 628, 592, 559, 528, 498, 470, 444, 419, 395, 373, 352, 332, 314, 296, 280, 264, 249, 235, 222, 209, 198, 187, 176, 166, 157, 148, 140, 132, 125, 118},
    {881, 832, 785, 741, 699, 660, 623, 588, 555, 524, 494, 467, 441, 416, 392, 370, 350, 330, 312, 294, 278, 262, 247, 233, 220, 208, 196, 185, 175, 165, 156, 147, 139, 131, 123, 117},
    {875, 826, 779, 736, 694, 655, 619, 584, 551, 520, 491, 463, 437, 413, 390, 368, 347, 328, 309, 292, 276, 260, 245, 232, 219, 206, 195, 184, 174, 164, 155, 146, 138, 130, 123, 116},
    {868, 820, 774, 730, 689, 651, 614, 580, 547, 516, 487, 460, 434, 410, 387, 365, 345, 325, 307, 290, 274, 258, 244, 230, 217, 205, 193, 183, 172, 163, 154, 145, 137, 129, 122, 115},
    {862, 814, 768, 725, 684, 646, 610, 575, 543, 513, 484, 457, 431, 407, 384, 363, 342, 323, 305, 288, 272, 256, 242, 228, 216, 203, 192, 181, 171, 161, 152, 144, 136, 128, 121, 114},
};
static const unsigned vibrato_wave[32] = {
    0, 24, 49, 74, 97, 120, 141, 161, 180, 197, 212, 224, 235, 244, 250, 253,
    255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97, 74, 49, 24
};

static unsigned be16(const uint8_t *p)
{
    return (unsigned)p[0] * 256 + p[1];
}

bool xtr_music_start(XtrMusic *music, const uint8_t *data, size_t size, unsigned order, unsigned muted)
{
    memset(music, 0, sizeof(*music));
    if (!data || size < MOD_PATTERNS || memcmp(data + MOD_SIGNATURE, "M.K.", 4))
        return false;
    const unsigned count = data[MOD_LENGTH];
    if (count == 0 || count > 128 || order >= count)
        return false;

    unsigned highest = 0;
    // The original player scans the entire order table for the sample offset.
    for (unsigned i = 0; i < 128; ++i) {
        unsigned pattern = data[MOD_ORDERS + i];
        if (pattern >= 128) return false;
        if (pattern > highest) highest = pattern;
    }
    size_t offset = MOD_PATTERNS + (highest + 1) * PATTERN_BYTES;
    if (offset > size) return false;
    for (unsigned i = 1; i < 32; ++i) {
        const uint8_t *h = data + MOD_HEADERS + (i - 1) * MOD_HEADER_SIZE;
        unsigned length = be16(h + 22) * 2;
        unsigned loop = be16(h + 26) * 2;
        unsigned repeat = be16(h + 28) * 2;
        if (length > size - offset || h[24] > 15 || h[25] > 64 ||
            loop > length || (repeat > 2 && repeat > length - loop))
            return false;
        music->sample[i] = (XtrMusicSample){offset, length, loop, repeat, h[24], h[25]};
        offset += length;
    }
    for (size_t p = MOD_PATTERNS; p < MOD_PATTERNS + (highest + 1) * PATTERN_BYTES; p += 4)
        if ((data[p] & 0xf0) > 0x10)
            return false;

    music->module = data;
    music->orders = count;
    music->order = order;
    music->muted = muted;
    music->speed = 6;
    music->tempo = 125;
    music->playing = true;
    music->tick_clock = (int64_t)(TIMER_NUMERATOR / music->tempo) * XTR_MUSIC_RATE;
    return true;
}

void xtr_music_stop(XtrMusic *music)
{
    music->playing = false;
    music->module = NULL;
}

bool xtr_menu_theme_request(XtrMenuTheme *theme, const uint8_t *asset, size_t bytes, bool suppressed)
{
    /* $86d246 starts the theme only on the first request after release. */
    if (theme->asset) return true;
    if (!asset || !bytes) return false;
    if (!suppressed && !xtr_music_start(&theme->player, asset, bytes, 0, 0))
        return false;
    theme->asset = asset;
    theme->bytes = bytes;
    return true;
}

bool xtr_menu_theme_restart(XtrMenuTheme *theme, bool suppressed)
{
    /* The main menu and Save Setup both stop and restart the same module. */
    xtr_music_stop(&theme->player);
    return suppressed || !theme->asset ||
           xtr_music_start(&theme->player, theme->asset, theme->bytes, 0, 0);
}

void xtr_menu_theme_release(XtrMenuTheme *theme)
{
    xtr_music_stop(&theme->player);
    theme->asset = NULL;
    theme->bytes = 0;
}

bool xtr_music_seek(XtrMusic *music, unsigned order)
{
    if (!music->playing || order >= music->orders) return false;
    music->order = order;
    music->row = music->tick = 0;
    return true;
}

static unsigned note_index(const uint16_t *table, unsigned period)
{
    unsigned n = 0;
    while (n < 35 && period < table[n]) ++n;
    return n;
}

static void set_period(XtrMusicVoice *voice, unsigned period)
{
    if (period == voice->output_period) return;
    voice->output_period = period;
    voice->step = period ? ((uint64_t)PAL_PCM_RATE << 32) / ((uint64_t)XTR_MUSIC_RATE * period) : 0;
}

static void change_volume(XtrMusicVoice *v, int delta)
{
    int volume = (int)v->volume + delta;
    v->volume = volume < 0 ? 0 : volume > 64 ? 64 : (unsigned)volume;
}

static void volume_slide(XtrMusicVoice *voice)
{
    unsigned up = voice->parameter >> 4;
    change_volume(voice, up ? (int)up : -(int)(voice->parameter & 15));
}

static void select_instrument(XtrMusicVoice *voice, const XtrMusicSample *sample, unsigned instrument)
{
    voice->instrument = instrument;
    voice->sample_start = (unsigned)sample->offset;
    voice->sample_length = sample->loop_start ? sample->loop_start + sample->loop_length : sample->length;
    if (voice->sample_length > sample->length) voice->sample_length = sample->length;
    voice->volume = sample->volume;
}

static void trigger(XtrMusicVoice *voice)
{
    voice->playing_start = voice->sample_start;
    voice->playing_length = voice->sample_length;
    voice->phase = 0;
    ++voice->generation;
    voice->vibrato_phase = 0;
    set_period(voice, voice->period);
}

static void sample_offset(XtrMusicVoice *voice)
{
    if (voice->parameter) voice->offset_memory = voice->parameter;
    const unsigned offset = voice->offset_memory * 256;
    if (offset < voice->sample_length) {
        voice->sample_start += offset;
        voice->sample_length -= offset;
    } else if (voice->sample_length > 2)
        voice->sample_length = 2;
}

static void portamento(XtrMusicVoice *v)
{
    if (!v->target) return;
    if (v->period < v->target) {
        v->period += v->slide_speed;
        if (v->period >= v->target) v->period = v->target;
    } else {
        const unsigned difference = v->period - v->target;
        v->period = difference <= v->slide_speed ? v->target : v->period - v->slide_speed;
    }
    if (v->period == v->target) v->target = 0;
    set_period(v, v->period);
}

static void vibrato(XtrMusicVoice *v, unsigned parameter)
{
    if (parameter & 15) v->vibrato = (v->vibrato & 0xf0) | (parameter & 15);
    if (parameter & 0xf0) v->vibrato = (v->vibrato & 15) | (parameter & 0xf0);
    if (!v->period) return;
    const unsigned delta = (vibrato_wave[(v->vibrato_phase >> 2) & 31] * (v->vibrato & 15)) >> 7;
    set_period(v, v->vibrato_phase < 128 ? v->period + delta : v->period - delta);
    v->vibrato_phase = (v->vibrato_phase + ((v->vibrato >> 2) & 0x3c)) & 255;
}

static void continuation(XtrMusic *music, XtrMusicVoice *v)
{
    const unsigned p = v->parameter, tick = music->tick;
    switch (v->command) {
    case 0:
        if (p && v->period && tick % 3) {
            unsigned n = note_index(periods[0], v->period) + (tick % 3 == 1 ? p >> 4 : p & 15);
            set_period(v, n < 36 ? periods[0][n] : v->period);
        } else set_period(v, v->period);
        break;
    case 1:
        v->period = v->period > 113 + p ? v->period - p : 113;
        set_period(v, v->period);
        break;
    case 2:
        v->period = v->period + p < 856 ? v->period + p : 856;
        set_period(v, v->period);
        break;
    case 3: portamento(v); break;
    case 4: vibrato(v, p); break;
    case 5: portamento(v); volume_slide(v); break;
    case 6: vibrato(v, 0); volume_slide(v); break;
    case 0xa: set_period(v, v->period); volume_slide(v); break;
    case 0xe:
        if (p >> 4 == 9 && (p & 15) && tick % (p & 15) == 0) trigger(v);
        if (p >> 4 == 0xd && (p & 15) == tick && v->note) trigger(v);
        break;
    default: break;
    }
}

static void read_row(XtrMusic *music)
{
    const unsigned pattern = music->module[MOD_ORDERS + music->order];
    const uint8_t *cell = music->module + MOD_PATTERNS + pattern * PATTERN_BYTES + music->row * ROW_BYTES;
    unsigned next_order = music->order, next_row = music->row + 1;
    unsigned break_row = 0;
    int loop_row = -1;
    bool jump = false;

    for (unsigned channel = 0; channel < XTR_MUSIC_VOICES; ++channel, cell += 4) {
        if (music->muted & (1u << channel)) continue;
        XtrMusicVoice *voice = &music->voice[channel];
        unsigned instrument = (cell[0] & 0xf0) | (cell[2] >> 4);
        if (instrument) select_instrument(voice, &music->sample[instrument], instrument);
        const XtrMusicSample *sample = &music->sample[voice->instrument];
        const unsigned note = voice->note = be16(cell) & 4095;
        const unsigned command = voice->command = cell[2] & 15;
        const unsigned p = voice->parameter = cell[3];
        const unsigned x = p >> 4, y = p & 15;
        if (command == 9 && note) sample_offset(voice);
        if (note) {
            if (command == 3 || command == 5) {
                unsigned n = note_index(periods[sample->finetune], note);
                if ((sample->finetune & 8) && n) --n;
                voice->target = periods[sample->finetune][n];
            } else {
                voice->period = sample->finetune ? periods[sample->finetune][note_index(periods[0], note)] : note;
                if (command != 0xe || x != 0xd || y == 0) trigger(voice);
            }
        } else if (command == 9) sample_offset(voice);
        if (command == 3 && p) voice->slide_speed = p;

        if (command != 0xe || (x != 0xd && x != 9))
            set_period(voice, voice->period);
        // The original refreshes each voice's reload sample after each row.
        voice->reload_start = (unsigned)sample->offset + sample->loop_start;
        voice->reload_length = sample->loop_length > 2 ? sample->loop_length : 0;
        switch (command) {
        case 0xb: next_order = p; break_row = 0; jump = true; break;
        case 0xc: voice->volume = p < 64 ? p : 64; break;
        case 0xd:
            break_row = 10 * x + y;
            if (break_row >= 64) break_row = 0;
            if (!jump) next_order = music->order + 1;
            jump = true;
            break;
        case 0xe:
            if (x == 6) {
                if (!y) voice->loop_row = music->row;
                else {
                    if (!voice->loop_count) voice->loop_count = y;
                    else --voice->loop_count;
                    if (voice->loop_count) loop_row = (int)voice->loop_row;
                }
            } else if (x == 9 && y && !note) trigger(voice);
            else if (x == 0xb) change_volume(voice, -(int)y);
            break;
        case 0xf:
            if (!p) xtr_music_stop(music);
            else if (p < 32) music->speed = p;
            else music->tempo = p;
            break;
        default: break;
        }
    }
    if (loop_row >= 0) next_row = (unsigned)loop_row;
    if (jump) next_row = break_row;
    else if (next_row == 64) {
        next_row = 0;
        ++next_order;
    }
    music->order = next_order < music->orders ? next_order : 0;
    music->row = next_row;
}

void xtr_music_tick(XtrMusic *music)
{
    if (!music->playing) return;
    if (++music->tick >= music->speed) {
        music->tick = 0;
        read_row(music);
    } else {
        for (unsigned i = 0; i < XTR_MUSIC_VOICES; ++i)
            if (!(music->muted & (1u << i))) continuation(music, &music->voice[i]);
    }
}

void xtr_music_advance_field(XtrMusic *music)
{
    if (!music->playing) return;
    music->tick_clock -= (int64_t)(XTR_MUSIC_RATE / 50) * PAL_TIMER_RATE;
    while (music->playing && music->tick_clock <= -PAL_TIMER_RATE) {
        xtr_music_tick(music);
        if (music->playing)
            music->tick_clock += (int64_t)(TIMER_NUMERATOR / music->tempo) * XTR_MUSIC_RATE;
    }
}

void xtr_music_mix(XtrMusic *music, int16_t *pcm, size_t frames)
{
    memset(pcm, 0, frames * 2 * sizeof(*pcm));
    for (size_t frame = 0; frame < frames && music->playing;) {
        if (music->tick_clock <= 0) {
            xtr_music_tick(music);
            if (!music->playing) break;
            music->tick_clock += (int64_t)(TIMER_NUMERATOR / music->tempo) * XTR_MUSIC_RATE;
        }
        /* A tracker tick is the only point at which another voice can
           change a channel's settings. Mix each channel up to that tick. */
        const uint64_t until_tick = music->tick_clock > 0 ?
            1 + (uint64_t)(music->tick_clock - 1) / PAL_TIMER_RATE : 1;
        const size_t span = until_tick < frames - frame ? (size_t)until_tick : frames - frame;
        const size_t limit = frame + span;
        music->tick_clock -= (int64_t)span * PAL_TIMER_RATE;
        for (unsigned i = 0; i < XTR_MUSIC_VOICES; ++i) {
            XtrMusicVoice *v = &music->voice[i];
            if (!v->playing_length || !v->step || (music->muted & (1u << i))) continue;
            unsigned length = v->playing_length;
            const uint8_t *sample = music->module + v->playing_start;
            const unsigned side = i == 1 || i == 2;
            const int gain = (int)v->volume * 2;
            uint64_t phase = v->phase;
            for (size_t t = frame; t < limit;) {
                t += xtr_pcm_mix_span(sample, length, pcm + 2 * t + side, limit - t, gain, v->step, &phase);
                uint32_t index = (uint32_t)(phase >> 32);
                if (index >= length) {
                    index -= length;
                    v->playing_start = v->reload_start;
                    v->playing_length = length = v->reload_length;
                    if (!length) {
                        phase = 0;
                        break;
                    }
                    sample = music->module + v->playing_start;
                    if (index >= length) index %= length;
                    phase = (uint64_t)index << 32 | (uint32_t)phase;
                }
            }
            v->phase = phase;
        }
        frame = limit;
    }
}
