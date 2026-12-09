#include "front_music.h"
#include "frontend_startup.h"
#include "menu_ram.h"
#include "race_music.h"
#include "race_sound_transport.h"
#include "startup_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "race_music.c:%d: %s\n", __LINE__, #test); exit(1); } } while (0)

enum {
    CATALOGUE = XTR_CATALOG_BASE + XTR_CATALOG_MODULES,
    COUNT = XTR_CATALOG_BASE + XTR_CATALOG_MODULE_COUNT,
    CHOICE = XTR_BOOT_PREFERENCES + 0x12, PREF_AUDIO = XTR_BOOT_PREFERENCES + 0x10,
    PREF_CUE = XTR_BOOT_PREFERENCES + 0x11, PREF_MODULE = XTR_BOOT_PREFERENCES + 0x14,
};

typedef struct {
    XtrNativeStorage memory;
    XtrFrontHeap heap;
    XtrCallbackState frame;
    unsigned suspend, reset, draws, released;
    uint16_t requested;
} Fixture;

static uint8_t *span(void *ctx, uint32_t addr, uint32_t size)
{
    return xtr_storage_write_span(ctx, addr, size);
}

static void menu_call(void *ctx, uint32_t entry)
{
    Fixture *f = ctx;
    switch (entry) {
    case 0x86c65a:
        ++f->suspend;
        f->requested = (uint16_t)f->frame.d[1];
        break;
    case 0x86c674: ++f->reset; break;
    case 0x87bfaa:
        CHECK(f->frame.d[0] == 2);
        f->frame.d[0] = f->draws++ ? 1 : 0; /* The first draw repeats slot 1. */
        break;
    default: CHECK(false);
    }
}

static void catalogue_entry(XtrMenuMemory m, unsigned slot, const char *name, uint8_t cue)
{
    uint8_t entry[XTR_CATALOG_MODULE_BYTES] = {0};
    const size_t size = strlen(name);
    CHECK(size <= XTR_MODULE_NAME_BYTES);
    memcpy(entry, name, size);
    entry[XTR_MODULE_NAME_BYTES] = cue;
    CHECK(xtr_storage_load(m.context, CATALOGUE + slot * XTR_CATALOG_MODULE_BYTES, entry, sizeof entry));
}

static void check_ok(XtrFrontMusicFault fault)
{
    CHECK(!fault.reason && fault.heap == XTR_FRONT_HEAP_OK && fault.file == XTR_FILE_OK);
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    Fixture f = {0};
    CHECK(xtr_storage_create(&f.memory) && xtr_front_heap_init(&f.heap));
    XtrCallbackState *cpu = &f.frame;
    const XtrMenuMemory m = {&f.memory, span};
    const XtrFrontMusicHost loader = {{argv[1], NULL, NULL}, &f.memory, &f.heap, &f.released, &f, menu_call};
    catalogue_entry(m, 1, "mod.Death-Lock", 1);
    catalogue_entry(m, 2, "mod.Harsh", 2);
    xtr_menu_write16(m, COUNT, 3);
    xtr_menu_write8(m, PREF_AUDIO, XTR_SFX_ENABLED | XTR_TRACKER_ENABLED);
    xtr_menu_write16(m, CHOICE, 1);
    cpu->d[1] = 0xaabbffff;
    check_ok(xtr_front_music_load(cpu, &loader));
    const uint32_t first = xtr_menu_read32(m, XTR_MODULE_POINTER);
    CHECK(first == XTR_FRONT_LOW_START && xtr_menu_read32(m, PREF_MODULE) == first);
    CHECK(cpu->d[1] == 0xaabb0001 && cpu->a[0] == XTR_BOOT_PREFERENCES && !cpu->z);
    CHECK(xtr_menu_read8(m, PREF_CUE) == 1 && f.suspend == 1 && f.reset == 1 && !f.released);

    XtrRaceAudio effects = {0};
    XtrMusic player = {0};
    const XtrRaceMusicHost playback = {m, &effects, &player};
    cpu->d[0] = 3;
    cpu->d[1] = first;
    cpu->d[2] = 1;
    cpu->a[0] = 0x920400;
    xtr_menu_write16(m, 0x8e141c, 2);
    xtr_race_music_prepare(cpu, playback);
    CHECK(xtr_menu_read32(m, 0x9217de) == first && xtr_menu_read32(m, 0x920304) == 0x920400);
    CHECK(!player.playing && xtr_menu_read8(m, 0x920300) == 2 && xtr_menu_read8(m, 0x920302) == 0xff);
    CHECK(xtr_menu_read8(m, 0x9202b2) == XTR_TRACKER_RESERVED && xtr_menu_read8(m, 0x9202c2) == XTR_SFX_FREE);
    CHECK(!xtr_race_music_green(cpu, playback) && !player.playing && cpu->z);
    xtr_menu_write16(m, 0x912c16, 1);
    for (unsigned i = 0; i < 4; ++i) effects.voice[i].size = 1;
    CHECK(!xtr_race_music_green(cpu, playback) && player.playing && player.order == 0 && player.muted == 12);
    CHECK(effects.voice[0].size && effects.voice[1].size && !effects.voice[2].size && !effects.voice[3].size);
    const XtrEffectMemory notice = {.context = &f.memory, .memory = span};
    xtr_race_music_notice(cpu, playback, notice);
    CHECK(player.order == 1 && xtr_menu_read8(m, 0x9217ca) == 1);
    CHECK(!xtr_race_music_toggle(cpu, playback) && !player.playing && effects.voice[0].size);
    CHECK(!xtr_race_music_toggle(cpu, playback) && player.playing);
    xtr_race_music_stop(cpu, playback);
    CHECK(!player.playing && !xtr_menu_read8(m, 0x920302));

    xtr_menu_write16(m, 0x8e141c, 3);
    cpu->d[0] = 3;
    cpu->d[1] = first;
    xtr_race_music_prepare(cpu, playback);
    CHECK(!xtr_race_music_green(cpu, playback) && !xtr_menu_read32(m, 0x9217de) && !player.playing);
    check_ok(xtr_front_music_load(cpu, &loader)); /* Reuse the first module. */
    CHECK(f.suspend == 1 && f.reset == 1 && !f.released);
    xtr_menu_write16(m, CHOICE, UINT16_MAX);
    check_ok(xtr_front_music_load(cpu, &loader));
    CHECK(f.draws == 2 && f.released == 1 && f.suspend == 2 && f.reset == 2);
    CHECK(xtr_menu_read8(m, PREF_CUE) == 2 && f.requested == 2);

    xtr_menu_write16(m, CHOICE, 0);
    check_ok(xtr_front_music_load(cpu, &loader));
    CHECK(!xtr_menu_read32(m, PREF_MODULE) && xtr_menu_read32(m, XTR_MODULE_POINTER) && f.released == 1);
    xtr_menu_write8(m, PREF_AUDIO, XTR_SFX_ENABLED);
    check_ok(xtr_front_music_load(cpu, &loader));
    CHECK(!xtr_menu_read32(m, XTR_MODULE_POINTER) && !xtr_menu_read32(m, XTR_MODULE_LENGTH) && f.released == 2);
    CHECK(f.suspend == 3 && f.reset == 3 && cpu->a[6] == XTR_FRONT_EXEC_BASE);

    catalogue_entry(m, 2, "mod.NotBundled", 0);
    xtr_menu_write16(m, CHOICE, 2);
    xtr_menu_write8(m, PREF_AUDIO, XTR_TRACKER_ENABLED);
    const XtrFrontMusicFault absent = xtr_front_music_load(cpu, &loader);
    CHECK(absent.file == XTR_FILE_ABSENT && absent.address == XTR_FRONT_MUSIC_LOAD);
    CHECK(!strcmp(absent.path, "Modules/mod.NotBundled") && !xtr_menu_read32(m, XTR_MODULE_POINTER));
    check_ok(xtr_front_music_release(cpu, &loader));
    CHECK(f.released == 2);
    xtr_race_audio_destroy(&effects);
    xtr_front_heap_destroy(&f.heap);
    xtr_storage_destroy(&f.memory);
    return 0;
}
