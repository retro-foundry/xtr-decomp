#include "tracker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "%s failed at line %d\n", #test, __LINE__); exit(1); \
} } while (0)

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    CHECK(f && fseek(f, 0, SEEK_END) == 0);
    long length = ftell(f);
    CHECK(length > 0 && fseek(f, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, f) == (size_t)length);
    CHECK(fclose(f) == 0);
    *size = (size_t)length;
    return data;
}

static void inspect_module(const char *path, unsigned ticks, unsigned mask)
{
    size_t size;
    uint8_t *data = load(path, &size);
    XtrMusic music;
    CHECK(xtr_music_start(&music, data, size, 0, mask));
    for (unsigned t = 0; t < ticks; ++t) {
        unsigned order = music.order, row = music.row;
        xtr_music_tick(&music);
        printf("%u %u %u %u %u", t + 1, music.tick, order, row, music.tempo);
        for (unsigned c = 0; c < 4; ++c)
            printf(" %u %u", music.voice[c].output_period, music.voice[c].volume);
        puts("");
    }
    free(data);
}

static void verify_theme_lifetime(const uint8_t *data, size_t size)
{
    XtrMenuTheme theme = {0};
    CHECK(!xtr_menu_theme_request(&theme, data, 1083, false));
    CHECK(!theme.asset && !theme.player.playing);
    CHECK(xtr_menu_theme_request(&theme, data, size, false));
    for (unsigned t = 0; t < 19; ++t) xtr_music_tick(&theme.player);
    CHECK(theme.player.row == 3 && theme.player.tick == 1);
    CHECK(xtr_menu_theme_request(&theme, NULL, 0, false));
    CHECK(theme.player.row == 3 && theme.player.tick == 1);
    CHECK(xtr_menu_theme_restart(&theme, false));
    CHECK(theme.player.playing && !theme.player.row && !theme.player.tick && theme.player.module == data);
    xtr_menu_theme_release(&theme);
    CHECK(!theme.asset && !theme.bytes && !theme.player.playing && !theme.player.module);

    CHECK(xtr_menu_theme_request(&theme, data, size, true));
    CHECK(theme.asset == data && !theme.player.playing);
    CHECK(xtr_menu_theme_request(&theme, data, size, false) && !theme.player.playing);
    CHECK(xtr_menu_theme_restart(&theme, true) && !theme.player.playing);
    CHECK(xtr_menu_theme_restart(&theme, false) && theme.player.playing);
    xtr_menu_theme_release(&theme);
}

static void catalogue(const char *assets)
{
    static const struct { const char *name; unsigned order; } modules[] = {
        {"Mod.Theme", 0}, {"Mod.BrainForSale", 1}, {"mod.Dance", 25},
        {"mod.Death-Lock", 0}, {"mod.Harlem", 0}, {"mod.Harsh", 1}, {"Mod.Jungle", 1},
        {"mod.Psycho-Drain", 30}, {"mod.Rock", 1}, {"mod.Techno", 25}
    };
    for (unsigned i = 0; i < sizeof(modules) / sizeof(*modules); ++i) {
        char path[1024];
        int count = snprintf(path, sizeof(path), "%s/Modules/%s", assets, modules[i].name);
        CHECK(count >= 0 && (size_t)count < sizeof(path));
        size_t size;
        uint8_t *data = load(path, &size);
        XtrMusic a, b, hardware;
        CHECK(!xtr_music_start(&a, data, 1083, 0, 0));
        CHECK(!xtr_music_start(&a, data, size - 1, 0, 0));
        CHECK(!xtr_music_start(&a, data, size, 128, 0));
        unsigned muted = i == 0 ? 0 : 12;
        CHECK(xtr_music_start(&a, data, size, modules[i].order, muted));
        b = hardware = a;
        unsigned audible = 0;
        for (unsigned f = 0; f < 500; ++f) {
            int16_t pcm[1920], split[1920];
            xtr_music_mix(&a, pcm, 960);
            xtr_music_mix(&b, split, 177);
            xtr_music_mix(&b, split + 354, 783);
            xtr_music_advance_field(&hardware);
            CHECK(memcmp(pcm, split, sizeof(pcm)) == 0);
            for (unsigned j = 0; j < 1920; ++j) audible += pcm[j] != 0;
            CHECK(a.playing && a.order < a.orders && a.row < 64);
            CHECK(a.order == b.order && a.row == b.row && a.tick == b.tick);
            CHECK(a.order == hardware.order && a.row == hardware.row && a.tick == hardware.tick &&
                  a.tick_clock == hardware.tick_clock);
            for (unsigned voice = 0; voice < XTR_MUSIC_VOICES; ++voice) {
                CHECK(a.voice[voice].generation == hardware.voice[voice].generation);
                CHECK(a.voice[voice].output_period == hardware.voice[voice].output_period);
                CHECK(a.voice[voice].volume == hardware.voice[voice].volume);
            }
        }
        CHECK(audible > 100000);
        if (i == 0) {
            verify_theme_lifetime(data, size);
            CHECK(xtr_music_start(&a, data, size, 0, 0));
            for (unsigned t = 0; t < 5; ++t) xtr_music_tick(&a);
            CHECK(a.tick == 5 && a.row == 0);
            xtr_music_tick(&a);
            CHECK(a.tick == 0 && a.row == 1);
            CHECK(a.voice[0].output_period == 508 && a.voice[0].volume == 53);
        } else {
            const unsigned before = a.voice[0].output_period;
            const int64_t clock = a.tick_clock;
            CHECK(xtr_music_seek(&a, modules[i].order));
            CHECK(a.order == modules[i].order && !a.row && !a.tick);
            CHECK(a.tick_clock == clock && a.voice[0].output_period == before);
        }
        xtr_music_stop(&a);
        int16_t pcm[12];
        memset(pcm, 0xff, sizeof(pcm));
        xtr_music_mix(&a, pcm, 6);
        for (unsigned j = 0; j < 12; ++j) CHECK(pcm[j] == 0);
        free(data);
    }
}

int main(int argc, char **argv)
{
    CHECK(argc >= 2 && argc <= 4);
    if (argc >= 3) inspect_module(argv[1], (unsigned)strtoul(argv[2], NULL, 10),
                                  argc == 4 ? (unsigned)strtoul(argv[3], NULL, 10) : 0);
    else catalogue(argv[1]);
    return 0;
}
