#include "asset_files.h"
#include "front_assets.h"
#include "frontend_services.h"
#include "menu_ram.h"
#include "native_storage.h"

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

enum { BASE = 0x870000, RAM_BYTES = 0x20000, NAME = 0x870400, TRACK_TABLE = 0x88096c, SOUND_TABLE = 0x88400c };

static uint8_t *span(void *context, uint32_t address, uint32_t size)
{
    CHECK(address >= BASE && (uint64_t)address + size <= BASE + RAM_BYTES);
    return (uint8_t *)context + (address - BASE);
}

static bool write_data(void *context, uint32_t address, const uint8_t *bytes, size_t size)
{
    if (address < BASE || size > RAM_BYTES || (uint64_t)address + size > BASE + RAM_BYTES) return false;
    memcpy(span(context, address, (uint32_t)size), bytes, size);
    return true;
}

static void invoke(XtrCallbackState *f, const XtrFrontAssetHost *h)
{
    const XtrFrontAssetFault fault = xtr_front_asset_step(f, h);
    if (fault.reason) fprintf(stderr, "%s at %08x\n", fault.reason, (unsigned)fault.address);
    CHECK(!fault.reason && fault.status == XTR_FILE_OK);
}

static void put_name(void *memory, const char *name)
{
    CHECK(strlen(name) < XTR_FRONT_ASSET_NAME);
    memcpy(span(memory, NAME, XTR_FRONT_ASSET_NAME), name, strlen(name) + 1);
}

static uint8_t *service_span(void *context, uint32_t address, uint32_t size)
{
    return xtr_storage_write_span(context, address, size);
}

static uint32_t service_read32(void *context, uint32_t address)
{
    return xtr_storage_peek32(context, address);
}

static bool service_write(void *context, uint32_t address, const uint8_t *bytes, size_t size)
{
    return xtr_storage_load(context, address, bytes, size);
}

static void verify_services(const char *assets, const char *base)
{
    char save[4096];
    child(save, base, "service-save");
    const XtrAssetRoots roots = {assets, NULL, save};
    XtrNativeStorage memory;
    CHECK(xtr_storage_create(&memory));
    const XtrMenuMemory data = {&memory, service_span};
    const XtrFrontServiceMemory m = {data, service_read32, service_write};
    XtrFrontServices s;
    const uint16_t entropy[] = {0x8824, 0x7265};
    CHECK(xtr_front_services_open(&s, m, roots, entropy, 2, 0));
    CHECK(xtr_menu_read32(data, 4) == XTR_FRONT_EXEC_BASE);
    XtrCallbackState f = {.a[7] = 0x9f1dfc, .d[1] = 0xffbbfeee, .x = 1};
    XtrFrontServiceFault fault;
    CHECK(!xtr_front_service_call(&s, &f, &fault) && f.a[7] == 0x9f1dfc);
    f.pc = XTR_FRONT_ENTROPY;
    CHECK(xtr_front_service_call(&s, &f, &fault) && !fault.reason);
    CHECK(f.d[1] == 0xffbb8824 && f.pc == XTR_FRONT_ENTROPY + 6 && f.a[7] == 0x9f1dfc && f.n && f.x);
    uint16_t word;
    CHECK(!xtr_front_service_entropy(&s, &word).reason && word == 0x7265);
    f.pc = XTR_FRONT_ENTROPY;
    CHECK(xtr_front_service_call(&s, &f, &fault) && fault.reason && fault.address == XTR_FRONT_ENTROPY);
    CHECK(s.calls == 1 && s.entropy_read == 2 && f.pc == XTR_FRONT_ENTROPY);

    const uint32_t stack = f.a[7], resume = 0x86c674;
    xtr_menu_write32(data, stack, resume);
    f.pc = XTR_FRONT_OPEN_LIBRARY;
    f.a[1] = NAME;
    f.d[0] = 0;
    CHECK(xtr_storage_load(&memory, NAME, (const uint8_t *)"XTremeRacing.library", sizeof "XTremeRacing.library"));
    CHECK(xtr_front_service_call(&s, &f, &fault) && !fault.reason && f.d[0] == XTR_RACING_LIBRARY);
    CHECK(f.pc == resume && f.a[7] == stack + 4 && s.calls == 2);

    f.pc = XTR_FRONT_ALLOCATE;
    f.d[0] = 13;
    f.d[1] = 0x10002;
    f.a[7] = stack;
    f.a[6] = 0;
    CHECK(xtr_front_service_call(&s, &f, &fault) && fault.reason && f.a[7] == stack && s.calls == 2);
    f.a[6] = XTR_FRONT_EXEC_BASE;
    memset(service_span(&memory, XTR_FRONT_LOW_START, 16), 0xcc, 16);
    CHECK(xtr_front_service_call(&s, &f, &fault) && !fault.reason && f.pc == resume);
    const uint32_t allocated = f.d[0];
    CHECK(allocated == XTR_FRONT_LOW_START && xtr_front_heap_contains(&s.heap, allocated, 13));
    CHECK(xtr_menu_read32(data, allocated + 8) == 0 && xtr_menu_read32(data, allocated + 12) == 0xcccccccc);
    f.pc = XTR_FRONT_FREE;
    f.a[1] = allocated;
    f.a[7] = stack;
    f.d[0] = 13;
    CHECK(xtr_front_service_call(&s, &f, &fault) && !fault.reason && f.pc == resume && s.calls == 4);
    CHECK(!xtr_front_heap_contains(&s.heap, allocated, 1));

    f.pc = XTR_FRONT_AVAILABLE;
    f.d[1] = 0x20004;
    f.a[7] = stack;
    CHECK(xtr_front_service_call(&s, &f, &fault) && !fault.reason && f.d[0] == XTR_FRONT_FAST_END - XTR_FRONT_FAST_START);
    f.pc = XTR_FRONT_FILE_READ;
    f.a[0] = NAME;
    f.a[1] = 0x877eea;
    f.a[6] = XTR_RACING_LIBRARY;
    f.a[7] = stack;
    f.d[1] = 0;
    CHECK(xtr_storage_load(&memory, NAME, (const uint8_t *)".controls", sizeof ".controls"));
    CHECK(xtr_front_service_call(&s, &f, &fault) && !fault.reason && f.pc == resume && f.d[0] == 0);
    CHECK(xtr_menu_read32(data, 0x877eea) == 0xcdcdcdcd && s.calls == 6);
    uint8_t disk[0x2600];
    uint8_t *laps = service_span(&memory, 0x878b3c, sizeof disk);
    laps[0] = 0x11;
    CHECK(xtr_front_service_save_lap_times(&s));
    laps[sizeof disk - 1] = 0xa9;
    CHECK(xtr_front_service_save_lap_times(&s));
    CHECK(xtr_front_service_read_setting(&s, ".laptimes", disk, sizeof disk) == XTR_FILE_OK);
    CHECK(!memcmp(laps, disk, sizeof disk));
    xtr_front_services_close(&s);
    xtr_storage_destroy(&memory);
}

static void verify_front_assets(const char *fixture_root)
{
    char assets[4096], dir[4096];
    child(assets, fixture_root, "Catalogue");
    child(dir, assets, "Tracks");
    const uint8_t bytes[] = {3, 1, 4, 1, 5, 9};
    fixture(dir, "alpha_2.TrK", bytes, sizeof bytes);
    fixture(dir, "Beta.A_1.trk", bytes, sizeof bytes);
    fixture(dir, "arena_D.Trk", bytes, sizeof bytes);
    fixture(dir, "bonus_1B.Trk", bytes, sizeof bytes);
    fixture(dir, "a_9.raw", bytes, sizeof bytes);
    child(dir, assets, "Sounds");
    fixture(dir, "zebra.sFx", bytes, sizeof bytes);
    fixture(dir, "Default.Sfx", bytes, sizeof bytes);
    uint8_t controls[56];
    memset(controls, 0xcd, sizeof controls);
    fixture(assets, ".controls", controls, sizeof controls);

    uint8_t *memory = malloc(RAM_BYTES);
    CHECK(memory);
    memset(memory, 0xcc, RAM_BYTES);
    XtrFrontHeap heap;
    CHECK(xtr_front_heap_init(&heap));
    const XtrFrontAssetHost host = {{.assets = assets}, {memory, span}, &heap, memory, write_data};
    XtrCallbackState frame = {.a[0] = TRACK_TABLE, .d[0] = 36, .pc = XTR_FRONT_LIST_TRACKS, .x = 1};
    invoke(&frame, &host);
    uint8_t *track = span(memory, TRACK_TABLE, 72);
    CHECK(frame.d[0] == 2 && !xtr_callback_flags(&frame));
    CHECK(!memcmp(track, "Beta\0A_1\0trk", 12) && track[12] == 0xcc);
    CHECK(!memcmp(track + 36, "alpha_2\0TrK", 11) && track[47] == 0xcc);
    frame.d[0] = 36;
    frame.d[1] = 4;
    invoke(&frame, &host);
    CHECK(frame.d[0] == 1 && !memcmp(track, "arena_D\0Trk", 11));
    frame = (XtrCallbackState){.a[0] = SOUND_TABLE, .d[0] = 32, .pc = XTR_FRONT_LIST_SOUNDS, .x = 1};
    invoke(&frame, &host);
    const uint8_t *sound = span(memory, SOUND_TABLE, 64);
    CHECK(frame.d[0] == 2 && !xtr_callback_flags(&frame));
    CHECK(!memcmp(sound, "Default\0Sfx\0", 12) && sound[12] == 0xcc);
    CHECK(!memcmp(sound + 32, "zebra\0sFx\0", 10) && sound[42] == 0xcc);

    frame = (XtrCallbackState){.a[0] = NAME, .a[6] = XTR_RACING_LIBRARY, .pc = XTR_FRONT_FILE_SIZE, .x = 1};
    put_name(memory, "Worlds/missing.256");
    invoke(&frame, &host);
    CHECK(frame.d[0] == UINT32_MAX && xtr_callback_flags(&frame) == (XTR_FLAG_EXTEND | XTR_FLAG_NEGATIVE));
    put_name(memory, ".controls");
    invoke(&frame, &host);
    CHECK(frame.d[0] == 56 && xtr_callback_flags(&frame) == XTR_FLAG_EXTEND);
    frame.pc = XTR_FRONT_FILE_READ;
    frame.a[1] = 0x877eea;
    invoke(&frame, &host);
    CHECK(frame.d[0] == 0 && !memcmp(span(memory, frame.a[1], 56), controls, 56));
    frame.a[1] += 2;
    XtrFrontAssetFault denied = xtr_front_asset_step(&frame, &host);
    CHECK(denied.reason && denied.address == frame.a[1]);

    put_name(memory, "tracks/ALPHA_2.trk");
    frame.a[1] = XTR_FRONT_FAST_START;
    CHECK(xtr_front_heap_claim(&heap, false, frame.a[1], 8) == XTR_FRONT_HEAP_OK);
    invoke(&frame, &host);
    CHECK(!memcmp(span(memory, frame.a[1], sizeof bytes), bytes, sizeof bytes));
    CHECK(span(memory, frame.a[1], 8)[sizeof bytes] == 0xcc);
    frame.a[6] = 0;
    denied = xtr_front_asset_step(&frame, &host);
    CHECK(denied.reason && denied.address == XTR_FRONT_FILE_READ);
    memset(span(memory, NAME, XTR_FRONT_ASSET_NAME), 'a', XTR_FRONT_ASSET_NAME);
    frame.pc = XTR_FRONT_FILE_SIZE_DIRECT;
    denied = xtr_front_asset_step(&frame, &host);
    CHECK(denied.reason && !strcmp(denied.reason, "unterminated FrontEnd file name"));
    xtr_front_heap_destroy(&heap);
    free(memory);
    puts("FrontEnd track and sound catalogue, file-size flags and read destinations passed");
    verify_services(assets, fixture_root);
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
    uint8_t exact[sizeof xpk];
    CHECK(xtr_asset_read_exact(assets, "gfx/packed.RAW", true, exact, sizeof exact) == XTR_FILE_OK);
    CHECK(!memcmp(exact, xpk, sizeof exact));
    CHECK(xtr_asset_read_exact(assets, "Gfx/Packed.raw", false, exact, sizeof exact - 1) == XTR_FILE_BAD_SIZE);
    CHECK(xtr_asset_read_exact(assets, "Tracks/Directory.trk", false, exact, sizeof exact) == XTR_FILE_ABSENT);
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
    verify_front_assets(argv[1]);
    return EXIT_SUCCESS;
}
