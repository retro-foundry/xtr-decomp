#include "race_sfx.h"

enum {
    ACTIVE = 0x01,
    RESERVED = 0x04,
    ONE_SHOT = 0x08,
    ENGINE_PITCH = 0x10,
    ENGINE_OWNER = 0x20,
    PINNED = 0x80,
    RESUME_ENGINE = 0x10,
    SAMPLE_RECORD_SIZE = 12
};

static bool tick_voice(XtrSfxVoice *voice, XtrSfxCar *car, XtrSfxReadSample read_sample, void *context)
{
    if (voice->flags & RESERVED)
        return true;
    if (voice->flags & ENGINE_PITCH) {
        XtrSfxSample sample;
        if (!read_sample(context, voice->sample, &sample))
            return false;
        const unsigned speed = car->speed < 0 ? (unsigned)-(int)car->speed : (unsigned)car->speed;
        unsigned adjustment = (speed * 19u) >> 8;
        if (car->mode == 12 && car->motion_state > 5)
            adjustment = ((speed * 12u) >> 8) + (unsigned)(car->motion_state - 5) * 6u;
        const uint16_t pitch = (uint16_t)(sample.period - adjustment);
        voice->period = (pitch & 0x8000u) || pitch < 124 ? 124 : pitch;
    } else if ((voice->flags & (ACTIVE | ONE_SHOT)) == (ACTIVE | ONE_SHOT)) {
        const bool still_running = voice->ticks > 1 && !(voice->ticks & 0x8000u);
        --voice->ticks;
        if (!still_running) {
            voice->flags &= ~ACTIVE;
            voice->ticks = 0;
            if (voice->owner & RESUME_ENGINE)
                car->cue = 1;
        }
    }
    return true;
}

static int engine_voice(const XtrSfxFrame *frame, unsigned owner)
{
    for (int i = 0; i < XTR_SFX_CHANNELS; ++i)
        if ((frame->voice[i].flags & ENGINE_OWNER) && (frame->voice[i].owner & owner))
            return i;
    return -1;
}

static bool enqueue(XtrSfxFrame *frame, unsigned channel, unsigned sample_id, bool global,
                    XtrSfxReadSample read_sample, void *context)
{
    XtrSfxSample sample;
    const uint32_t address = frame->bank + SAMPLE_RECORD_SIZE * sample_id;
    if (!frame->bank || !read_sample(context, address, &sample))
        return false;
    const unsigned owner = 1u << channel;
    unsigned output = channel;
    if (!(sample.flags & PINNED)) {
        if (frame->free_mask) {
            output = 0;
            while (output < XTR_SFX_CHANNELS && !(frame->free_mask & (1u << output)))
                ++output;
            if (output == XTR_SFX_CHANNELS)
                return false;
            frame->free_mask &= ~(1u << output);
        } else if (global) {
            return true;
        }
    }
    XtrSfxVoice *voice = &frame->voice[output];
    if (voice->flags & RESERVED)
        return true;
    if (!sample.period)
        return false;

    frame->pending_mask |= 1u << output;
    frame->pending_commit |= frame->channel_commit[output];
    if (voice->flags & ENGINE_PITCH)
        voice->owner |= RESUME_ENGINE;
    voice->owner = (voice->owner & 0xf0u) | owner;
    voice->sample = address;
    voice->flags = sample.flags;
    const unsigned rate = 0x11519u / sample.period;
    /* Original DIVU leaves the destination unchanged on overflow. */
    const unsigned words_per_field = rate > UINT16_MAX ? 0x1519u : rate;
    voice->ticks = (uint16_t)(sample.words / words_per_field);
    return true;
}

static bool update_car_engine(XtrSfxFrame *frame, unsigned channel,
                              XtrSfxReadSample read_sample, void *context)
{
    XtrSfxCar *car = &frame->car[channel];
    XtrSfxVoice *voice = &frame->voice[channel];
    if (car->stop & 1u) {
        if (voice->flags & ENGINE_PITCH) {
            voice->flags = (voice->flags & ~ENGINE_PITCH) | ONE_SHOT;
            voice->silence_after_sample = true;
        }
        voice->owner &= ~RESUME_ENGINE;
    }
    car->stop = 0;

    const bool attempt = frame->free_mask ? car->engine_level >= 70 :
        car->engine_level >= 100 && (voice->flags & ENGINE_PITCH);
    const unsigned owner = 1u << channel;
    if (attempt && car->motion_state <= 5) {
        if (engine_voice(frame, owner) < 0)
            return enqueue(frame, channel, 2, false, read_sample, context);
    } else if (attempt || car->engine_level < 70) {
        const int current = engine_voice(frame, owner);
        if (current >= 0) {
            XtrSfxVoice *engine = &frame->voice[current];
            engine->flags = (engine->flags & ~ENGINE_OWNER) | ONE_SHOT;
            engine->silence_after_sample = true;
        }
    }
    return true;
}

/* Original IRQ sound scheduler. Availability is sampled before expiry, so
 * a one-shot can request its returning engine now without freeing another
 * allocation slot until the next field. Local effects precede the global cue. */
bool xtr_sfx_field(XtrSfxFrame *frame, XtrSfxReadSample read_sample, void *context)
{
    if (frame->local_cars > XTR_SFX_CHANNELS)
        return false;
    frame->free_mask = 0;
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i)
        if (!(frame->voice[i].flags & (RESERVED | ENGINE_PITCH | ENGINE_OWNER | ACTIVE)))
            frame->free_mask |= 1u << i;
    for (unsigned i = 0; i < XTR_SFX_CHANNELS; ++i)
        if (!tick_voice(&frame->voice[i], &frame->car[i], read_sample, context))
            return false;
    for (unsigned i = 0; i < frame->local_cars; ++i) {
        if (!update_car_engine(frame, i, read_sample, context))
            return false;
        if (frame->car[i].cue && !enqueue(frame, i, frame->car[i].cue, false, read_sample, context))
            return false;
        frame->car[i].cue = 0;
    }
    if (frame->global_cue && !enqueue(frame, 0, frame->global_cue, true, read_sample, context))
        return false;
    frame->global_cue = 0;
    return true;
}
