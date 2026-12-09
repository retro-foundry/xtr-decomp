#include "race_sound_transport.h"
#include <stdlib.h>

#define CHECK(v) do { if (!(v)) abort(); } while (0)

int main(void)
{
    XtrRaceSoundTransport t = xtr_prepare_race_sound(0, 3, 1);
    CHECK(t.flags == XTR_SFX_ENABLED && t.music_mute == XTR_AUDIO_VOICES);
    xtr_toggle_race_sound(&t);
    CHECK(t.flags == XTR_SFX_ENABLED && t.sfx_voice[0] == XTR_SFX_FREE);

    t = xtr_prepare_race_sound(0x40000, 3, 2);
    CHECK(t.module == 0x40000 && t.flags == XTR_SFX_ENABLED);
    CHECK(t.music_mute == XTR_SHARED_SFX_VOICES && t.sfx_voice[0] == XTR_TRACKER_RESERVED);
    CHECK(t.sfx_voice[1] == XTR_TRACKER_RESERVED && t.sfx_voice[2] == XTR_SFX_FREE);
    xtr_toggle_race_sound(&t);
    CHECK(t.flags == 3 && t.music_mute == XTR_SHARED_SFX_VOICES);
    xtr_toggle_race_sound(&t);
    CHECK(t.flags == XTR_SFX_ENABLED && t.music_mute == XTR_AUDIO_VOICES);
    CHECK(t.sfx_voice[0] == XTR_SFX_FREE && t.sfx_voice[1] == XTR_SFX_FREE);
    CHECK(t.sfx_voice[2] == XTR_SFX_FREE && t.sfx_voice[3] == XTR_SFX_FREE);
    t = xtr_prepare_race_sound(0x40000, XTR_TRACKER_ENABLED, 4);
    CHECK(t.module == 0 && t.flags == 0 && t.music_mute == XTR_AUDIO_VOICES);
    return 0;
}
