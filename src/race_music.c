#include "race_music.h"
#include "front_music.h"
#include "menu_ram.h"
#include "race_hit_step.h"
#include "race_sound_transport.h"

enum {
    CAR_BASE = 0x8e16da, CAR_BYTES = 0xe2, LOCAL_CAR_COUNT = 0x8e141c,
    CONTROL_GROUP = 0x8e1414, CONTROL_TYPE = 0x8e1416, CONTROL_CAR = 0x8e1418,
    CAR_POINTER = 0x9202ac, NOTICE_CUE = 0x9202b1, VOICE_MAP = 0x9202b2, VOICE_BYTES = 8,
    SFX_REGISTERS = 0x9202ca, SFX_TICK = 0x9202fc, SFX_REPEAT = 0x9202fe, AUDIO_FLAGS = 0x920300,
    SFX_STEP = 0x920301, ACTIVE = 0x920302, SFX_SETTINGS = 0x920304,
    TRACKER_DATA = 0x9217c4, TRACKER_SPEED = 0x9217c8, TRACKER_TICK = 0x9217c9, TRACKER_ORDER = 0x9217ca,
    TRACKER_MUTE = 0x9217d1, TRACKER_ROW = 0x9217d2, TRACKER_TEMPO = 0x9217d8,
    ARMED_MODULE = 0x9217de, GREEN_TRACKER_ENABLED = 0x912c16, SOUND_CALLBACK_BASE = 0xdff000,
};

static void apply_transport(XtrMenuMemory m, const XtrRaceSoundTransport *state, unsigned voices)
{
    xtr_menu_write8(m, AUDIO_FLAGS, state->flags);
    const uint8_t kept = (uint8_t)(xtr_menu_read8(m, TRACKER_MUTE) & ~voices);
    xtr_menu_write8(m, TRACKER_MUTE, (uint8_t)(kept | (state->music_mute & voices)));
    for (unsigned i = 0; i < XTR_MUSIC_VOICES; ++i)
        if (voices & (1u << i)) xtr_menu_write8(m, VOICE_MAP + VOICE_BYTES * i, state->sfx_voice[i]);
}

void xtr_race_music_prepare(XtrCallbackState *f, XtrRaceMusicHost h)
{
    const XtrMenuMemory m = h.memory;
    const XtrRaceSoundTransport transport =
        xtr_prepare_race_sound(f->d[1], (uint8_t)f->d[0], (int16_t)xtr_menu_read16(m, LOCAL_CAR_COUNT));
    xtr_music_stop(h.player);
    xtr_menu_write32(m, SFX_SETTINGS, f->a[0]);
    xtr_menu_write8(m, NOTICE_CUE, (uint8_t)f->d[2]);
    xtr_menu_write32(m, ARMED_MODULE, transport.module);
    xtr_menu_write8(m, SFX_STEP, 0);
    xtr_menu_write16(m, SFX_TICK, 0);
    xtr_menu_write16(m, SFX_REPEAT, 0);
    apply_transport(m, &transport, XTR_AUDIO_VOICES);

    uint32_t car = CAR_BASE;
    xtr_callback_compare(f, 16, xtr_menu_read16(m, CONTROL_GROUP), 0);
    if (!f->z) {
        xtr_callback_compare(f, 16, xtr_menu_read16(m, CONTROL_TYPE), 1);
        if (f->z) car += CAR_BYTES * (uint32_t)xtr_menu_read16(m, CONTROL_CAR);
    }
    f->a[0] = car;
    f->a[5] = SFX_REGISTERS;
    f->a[6] = SOUND_CALLBACK_BASE;
    xtr_menu_write32(m, CAR_POINTER, car);
    xtr_menu_write8(m, ACTIVE, 0xff);
}

void xtr_race_music_stop(XtrCallbackState *f, XtrRaceMusicHost h)
{
    const uint8_t active = xtr_menu_read8(h.memory, ACTIVE);
    xtr_callback_test(f, 8, active);
    if (!active) return;
    f->a[6] = SOUND_CALLBACK_BASE;
    xtr_menu_write8(h.memory, ACTIVE, 0);
    xtr_music_stop(h.player);
}

void xtr_race_music_leave_scene(XtrCallbackState *f, XtrRaceMusicHost h)
{
    xtr_menu_write16(h.memory, 0x8e14a4, 0);
    f->a[6] = SOUND_CALLBACK_BASE;
    xtr_race_music_stop(f, h);
}

uint32_t xtr_race_music_toggle(XtrCallbackState *f, XtrRaceMusicHost h)
{
    const XtrMenuMemory m = h.memory;
    const uint32_t pointer = xtr_menu_read32(m, ARMED_MODULE);
    xtr_callback_test(f, 32, pointer);
    if (!pointer) return 0;

    XtrRaceSoundTransport transport = {.module = pointer, .flags = xtr_menu_read8(m, AUDIO_FLAGS)};
    f->z = !(transport.flags & XTR_TRACKER_ENABLED);
    xtr_toggle_race_sound(&transport);
    apply_transport(m, &transport, XTR_TRACKER_VOICES);
    xtr_race_audio_relinquish(h.effects, XTR_TRACKER_VOICES);
    if (!(transport.flags & XTR_TRACKER_ENABLED)) {
        xtr_music_stop(h.player);
        return 0;
    }
    const uint32_t size = xtr_menu_read32(m, XTR_MODULE_LENGTH);
    if (!size || pointer != xtr_menu_read32(m, XTR_MODULE_POINTER) ||
        !xtr_music_start(h.player, m.span(m.context, pointer, size), size, 0, transport.music_mute))
        return pointer;

    xtr_menu_write32(m, TRACKER_DATA, pointer);
    xtr_menu_write8(m, TRACKER_SPEED, 6);
    xtr_menu_write8(m, TRACKER_TICK, 0);
    xtr_menu_write8(m, TRACKER_ORDER, 0);
    xtr_menu_write16(m, TRACKER_ROW, 0);
    xtr_menu_write16(m, TRACKER_TEMPO, 125);
    xtr_callback_test(f, 16, 0);
    return 0;
}

uint32_t xtr_race_music_green(XtrCallbackState *f, XtrRaceMusicHost h)
{
    xtr_callback_test(f, 16, xtr_menu_read16(h.memory, GREEN_TRACKER_ENABLED));
    return f->z ? 0 : xtr_race_music_toggle(f, h);
}

void xtr_race_music_notice(XtrCallbackState *f, XtrRaceMusicHost h, XtrEffectMemory effects)
{
    xtr_hit_queue_notice(f, effects);
    if (h.player->playing) xtr_music_seek(h.player, xtr_menu_read8(h.memory, NOTICE_CUE));
}
