#include "race_sound_transport.h"

XtrModuleSetting xtr_adjust_module(int16_t selection, int16_t step, uint16_t count, uint8_t flags)
{
    int next = (int16_t)(selection + step);
    if (next < -1) next = -1;
    if (next >= count) next = count - 1;
    flags &= (uint8_t)~XTR_TRACKER_ENABLED;
    if (next) flags |= XTR_TRACKER_ENABLED;
    return (XtrModuleSetting){(int16_t)next, flags};
}

static void share_voices(XtrRaceSoundTransport *t, bool tracker)
{
    /* Voices 0/1 are reserved for MOD when enabled. 2/3 always belong to SFX. */
    t->sfx_voice[0] = t->sfx_voice[1] = tracker ? XTR_TRACKER_RESERVED : XTR_SFX_FREE;
    t->music_mute = tracker ? XTR_SHARED_SFX_VOICES : XTR_AUDIO_VOICES;
}

XtrRaceSoundTransport xtr_prepare_race_sound(uint32_t module, uint8_t flags, int16_t local_cars)
{
    if (local_cars > 2) module = 0;
    XtrRaceSoundTransport t = {.module = module, .flags = (uint8_t)(flags & ~XTR_TRACKER_ENABLED)};
    t.sfx_voice[2] = t.sfx_voice[3] = XTR_SFX_FREE;
    /* Claim the channels at race entry, but let the green signal start the tune. */
    share_voices(&t, module && (flags & XTR_TRACKER_ENABLED));
    return t;
}

void xtr_toggle_race_sound(XtrRaceSoundTransport *t)
{
    if (!t->module) return;
    t->flags ^= XTR_TRACKER_ENABLED;
    share_voices(t, (t->flags & XTR_TRACKER_ENABLED) != 0);
}
