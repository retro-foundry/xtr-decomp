#include "asset_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(bool passed, unsigned line, const char *expression)
{
    if (passed) return;
    fprintf(stderr, "Asset file fixture at line %u: %s\n", line, expression);
    exit(EXIT_FAILURE);
}

#define CHECK(x) check(x, __LINE__, #x)

static void child(char path[4096], const char *root, const char *suffix)
{
    const int written = snprintf(path, 4096, "%s/%s", root, suffix);
    CHECK(written > 0 && written < 4096);
}

static void fixture(const char *folder, const char *name, const uint8_t *data, size_t bytes)
{
    const XtrAssetRoots out = {.save = folder};
    CHECK(xtr_asset_write_setting(&out, name, data, bytes) == XTR_FILE_OK);
}

static bool contains(XtrAssetFile file, const void *expected, size_t size)
{
    return file.size == size && !memcmp(file.bytes, expected, size);
}

typedef struct { bool found, wrong; unsigned count; } List;

static bool list_tracks(void *context, const char *name)
{
    List *list = context;
    list->found |= !strcmp(name, "Circuit_1.Trk");
    list->wrong |= !strcmp(name, "Directory.trk");
    ++list->count;
    return true;
}

static bool stop_listing(void *context, const char *name)
{
    (void)context;
    (void)name;
    return false;
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    char assets[4096], packed[4096], save[4096], dir[4096];
    child(assets, argv[1], "AsSeTs");
    child(packed, argv[1], "Packed");
    child(save, argv[1], "nested/sav\xc3\xa9");
    const XtrAssetRoots roots = {assets, packed, save};
    const uint8_t track[] = {'F','O','R','M',0,1};
    const uint8_t raw[] = {1,2,3,4,5};
    const uint8_t xpk[] = {'X','P','K','Z',3,2,1};
    child(dir, assets, "Tracks");
    fixture(dir, "Circuit_1.Trk", track, sizeof track);
    child(dir, assets, "Tracks/Directory.trk");
    fixture(dir, "entry", track, sizeof track);
    child(dir, assets, "Gfx");
    fixture(dir, "Backdrop.raw", raw, sizeof raw);
    fixture(dir, "Test.raw", raw, sizeof raw);
    fixture(dir, "Packed.raw", xpk, sizeof xpk);
    child(dir, packed, "Gfx");
    fixture(dir, "Backdrop.raw", xpk, sizeof xpk);

    XtrAssetFile file;
    CHECK(xtr_asset_file_read(&roots, "tracks/circuit_1.TRK", XTR_FILE_ASSET, &file) == XTR_FILE_OK);
    CHECK(contains(file, track, sizeof track));
    xtr_asset_file_destroy(&file);
    CHECK(xtr_asset_file_read(&roots, "Gfx/Backdrop.raw", XTR_FILE_LEGACY_PACKED, &file) == XTR_FILE_OK);
    CHECK(contains(file, xpk, sizeof xpk));
    xtr_asset_file_destroy(&file);
    const XtrAssetRoots only_unpacked = {assets, NULL, save};
    CHECK(xtr_asset_file_read(&only_unpacked, "Gfx/Backdrop.raw", XTR_FILE_LEGACY_PACKED, &file) ==
          XTR_FILE_PACKED_BACKDROP_MISSING);
    CHECK(xtr_asset_file_read(&roots, "Gfx/Test.raw", XTR_FILE_LEGACY_PACKED, &file) == XTR_FILE_OK);
    CHECK(contains(file, raw, sizeof raw));
    xtr_asset_file_destroy(&file);
    CHECK(xtr_asset_file_read(&roots, "Gfx/Packed.raw", XTR_FILE_ASSET, &file) == XTR_FILE_COMPRESSED);
    CHECK(xtr_asset_file_read(&roots, "Worlds/Does_Not_Exist.256", XTR_FILE_ASSET, &file) == XTR_FILE_ABSENT);
    CHECK(xtr_asset_file_read(&roots, "Tracks/Directory.trk", XTR_FILE_ASSET, &file) == XTR_FILE_BAD_SIZE);
    const char *invalid[] = {"", "/Tracks/Circuit_1.Trk", "Tracks/../entry", "Tracks/./entry", "C:etc", "Tracks\\entry"};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        CHECK(xtr_asset_file_read(&roots, invalid[i], XTR_FILE_ASSET, &file) == XTR_FILE_INVALID_PATH);
        CHECK(!file.bytes && !file.size);
    }

    uint8_t laps[0x2600] = {0}, restored[0x2600];
    laps[0] = 3;
    fixture(assets, ".laptimes", laps, sizeof laps);
    fixture(save, ".laptimes", raw, sizeof raw); /* Wrong-size save is not selected. */
    CHECK(xtr_asset_read_setting(&roots, ".laptimes", restored, sizeof restored) == XTR_FILE_OK);
    CHECK(restored[0] == 3);
    laps[0] = 9;
    CHECK(xtr_asset_write_setting(&roots, ".laptimes", laps, sizeof laps) == XTR_FILE_OK);
    CHECK(xtr_asset_read_setting(&roots, ".laptimes", restored, sizeof restored) == XTR_FILE_OK);
    CHECK(!memcmp(restored, laps, sizeof laps));
    CHECK(xtr_asset_file_read(&roots, ".laptimes", XTR_FILE_LEGACY_RAW, &file) == XTR_FILE_OK);
    CHECK(contains(file, laps, sizeof laps));
    xtr_asset_file_destroy(&file);
    CHECK(xtr_asset_file_read(&roots, ".laptimes", XTR_FILE_ASSET, &file) == XTR_FILE_OK);
    CHECK(file.bytes[0] == 3);
    xtr_asset_file_destroy(&file);
    CHECK(xtr_asset_read_setting(&roots, ".laptimes", restored, 1) == XTR_FILE_BAD_SIZE);

    List list = {0};
    CHECK(xtr_asset_visit_files(&roots, "tracks", list_tracks, &list) == XTR_FILE_OK);
    CHECK(list.found && !list.wrong && list.count == 1);
    CHECK(xtr_asset_visit_files(&roots, "Tracks", stop_listing, NULL) == XTR_FILE_CALLBACK_FAILED);
    CHECK(xtr_asset_visit_files(&roots, "Does_Not_Exist", stop_listing, NULL) == XTR_FILE_ABSENT);
    puts("asset case lookup, packed fallback, save replacement and catalogue filesystem inputs passed");
    return EXIT_SUCCESS;
}
