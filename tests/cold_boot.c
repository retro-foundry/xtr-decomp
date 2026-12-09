#include "frontend_boot.h"
#include "frontend_field.h"
#include "front_assets.h"
#include "game_images.h"
#include "menu_flow.h"
#include "menu_ram.h"
#include "startup_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "cold_boot.c:%d: %s\n", __LINE__, #test); exit(1); } } while (0)

typedef struct {
    XtrNativeStorage storage;
    XtrFrontHeap heap;
    XtrCallbackState frame;
    XtrAssetRoots roots;
    unsigned entropy, reads, sound_calls;
} Game;

static uint8_t *span(void *context, uint32_t base, uint32_t size)
{
    return xtr_storage_write_span(&((Game *)context)->storage, base, size);
}

static uint16_t entropy(void *context)
{
    Game *g = context;
    const uint16_t values[] = {0x661a, 0x6639, 0x82d7, 0x8313};
    CHECK(g->entropy < sizeof values / sizeof *values);
    return values[g->entropy++];
}

static bool read_setting(void *context, const char *name, uint8_t *dst, uint32_t size)
{
    Game *g = context;
    CHECK(name && *name && dst && size);
    ++g->reads;
    return false;
}

static bool allocate_display(void *context)
{
    Game *g = context;
    const XtrMenuMemory m = {g, span};
    CHECK(g->frame.pc == XTR_MENU_DISPATCH_ENTRY && g->frame.a[7] == 0x9f1e00);
    CHECK(!memcmp(span(g, 0x9fb960, 10), "Objects/\0", 10));
    CHECK(!memcmp(span(g, 0x9fb96a, 14), "Backgrounds/\0", 14));
    const uint8_t *table = span(g, 0x9fcd2a, 30);
    CHECK(table[0] == 0 && table[1] == 0x91 && table[2] == 0x21);
    for (unsigned i = 3; i < 30; ++i) CHECK(table[i] == 9);
    g->frame.d[0] = 320u * 256u;
    g->frame.d[1] = 0x10002;
    CHECK(xtr_front_heap_allocate(&g->heap, m, &g->frame, false) == XTR_FRONT_HEAP_OK);
    xtr_menu_write32(m, 0x876408, g->frame.d[0]);
    return true;
}

static bool write_catalogue(void *context, uint32_t address, const uint8_t *bytes, size_t size)
{
    return xtr_storage_load(&((Game *)context)->storage, address, bytes, size);
}

static void sound_list(void *context, uint32_t address)
{
    Game *g = context;
    CHECK(address == XTR_FRONT_LIST_SOUNDS && !g->sound_calls);
    ++g->sound_calls;
    const XtrFrontAssetHost h = {g->roots, {g, span}, &g->heap, g, write_catalogue};
    const uint32_t previous = g->frame.pc;
    g->frame.pc = address;
    const XtrFrontAssetFault fault = xtr_front_asset_step(&g->frame, &h);
    CHECK(!fault.reason && fault.status == XTR_FILE_OK);
    g->frame.pc = previous;
}

static void image_ok(XtrImageFault fault)
{
    if (!fault.reason && fault.file == XTR_FILE_OK) return;
    fprintf(stderr, "image error (%d): %s\n", fault.file, fault.reason ? fault.reason : "file error");
    exit(1);
}

int main(int argc, char **argv)
{
    CHECK(argc == 4);
    Game g = {0};
    const XtrMenuMemory m = {&g, span};
    g.roots = (XtrAssetRoots){argv[3], NULL, NULL};
    CHECK(xtr_storage_create(&g.storage) && xtr_front_heap_init(&g.heap));
    image_ok(xtr_front_image_install(&g.storage, argv[1]));
    const XtrFrontendBoot boot = {m, g.roots, read_setting, entropy, allocate_display, sound_list};
    const XtrBootFault booted = xtr_frontend_boot(&g.frame, &boot);
    CHECK(!booted.reason && booted.file == XTR_FILE_OK && g.sound_calls == 1);
    CHECK(g.entropy == 4 && g.reads == 5);
    CHECK(g.frame.pc == XTR_MENU_DISPATCH_ENTRY && g.frame.a[6] == 0xdff000 && g.frame.a[7] == 0x9f1dfc);
    CHECK(xtr_menu_read32(m, g.frame.a[7]) == XTR_FRONTEND_SHUTDOWN);
    CHECK(xtr_menu_read32(m, 0x8765da) == XTR_BOOT_MENU_ART && xtr_menu_read32(m, 0x876630) == XTR_BOOT_FONT_ART);
    CHECK(xtr_menu_read16(m, XTR_CATALOG_BASE + XTR_CATALOG_MODULE_COUNT) > 2);
    CHECK(xtr_menu_read16(m, XTR_CATALOG_BASE + XTR_CATALOG_SOUND_COUNT) == 1);
    CHECK(!strcmp((const char *)span(&g, XTR_CATALOG_BASE + XTR_CATALOG_SOUND_SETS, 32), "default"));
    CHECK(xtr_menu_read16(m, 0x876894) == 1 && xtr_menu_read8(m, 0x8768c7) == 0xff);

    XtrRaceImage race = {0};
    /* A non-regular optional path is equivalent to an unbundled Race. */
    image_ok(xtr_race_image_open(&race, &g.heap, argv[3]));
    CHECK(!race.file.bytes && xtr_race_image_install(&race, &g.heap, &g.storage).reason);
    CHECK(xtr_race_image_open(&race, &g.heap, argv[1]).reason && !race.file.bytes);
    image_ok(xtr_race_image_open(&race, &g.heap, argv[2]));
    CHECK(race.data.entry == XTR_RACE_IMAGE_ENTRY && race.data.count == 8);
    CHECK(xtr_front_heap_contains(&g.heap, XTR_RACE_FAST_BASE, XTR_RACE_FAST_BYTES));
    CHECK(xtr_race_image_install(&race, &g.heap, &g.storage).reason);
    CHECK(xtr_front_heap_release(&g.heap, &g.frame,
                                xtr_menu_read32(m, 0x876408), 320u * 256u) == XTR_FRONT_HEAP_OK);
    CHECK(!xtr_front_heap_contains(&g.heap, XTR_RACE_LOW_BASE, XTR_RACE_LOW_BYTES));
    image_ok(xtr_race_image_install(&race, &g.heap, &g.storage));
    for (unsigned i = 0; i < race.data.count; ++i) {
        const XtrProgramHunk hunk = race.data.hunks[i];
        CHECK(!memcmp(span(&g, hunk.start, hunk.size), race.file.bytes + hunk.offset, hunk.size));
    }
    g.frame.d[4] = XTR_RACE_LOW_BASE;
    g.frame.d[5] = XTR_RACE_FAST_BASE;
    g.frame.d[6] = XTR_RACE_FAST_BYTES;
    g.frame.d[7] = XTR_RACE_LOW_BYTES;
    CHECK(xtr_front_heap_release_race_image(&g.heap, &g.frame) == XTR_FRONT_HEAP_OK);
    CHECK(!xtr_front_heap_contains(&g.heap, XTR_RACE_LOW_BASE, XTR_RACE_LOW_BYTES));
    CHECK(xtr_front_heap_contains(&g.heap, XTR_RACE_FAST_BASE, XTR_RACE_FAST_BYTES));
    image_ok(xtr_race_image_install(&race, &g.heap, &g.storage));
    xtr_race_image_close(&race);
    xtr_front_heap_destroy(&g.heap);
    xtr_storage_destroy(&g.storage);
    return 0;
}
