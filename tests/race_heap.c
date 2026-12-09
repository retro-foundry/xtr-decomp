#include "race_heap.h"
#include "race_buffers.h"
#include "race_lifecycle.h"
#include "menu_ram.h"
#include "native_storage.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint8_t bytes[1024];
    uint8_t entries[XTR_RACE_HEAP_BYTES], sum[4];
    uint32_t next, flags;
    uint32_t released[XTR_RACE_HEAP_SLOTS + 1];
    unsigned releases;
    int fail;
} Fixture;

static uint32_t allocate(void *context, uint32_t bytes, uint32_t flags)
{
    Fixture *f = context;
    f->flags = flags;
    if (f->fail || f->next + bytes >= sizeof f->bytes)
        return 0;
    const uint32_t address = f->next;
    f->next += bytes;
    return address;
}

static bool release(void *context, uint32_t address, uint32_t bytes)
{
    Fixture *f = context;
    assert(bytes >= 2);
    assert(f->releases < XTR_RACE_HEAP_SLOTS + 1);
    f->released[f->releases++] = address;
    return true;
}

static uint8_t *memory(void *context, uint32_t address, uint32_t bytes)
{
    Fixture *f = context;
    assert(address > 0 && address + bytes <= sizeof f->bytes);
    return f->bytes + address;
}

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "race_heap.c:%d: %s\n", __LINE__, #test); exit(1); } } while (0)

static uint8_t *live_span(void *ctx, uint32_t address, uint32_t size)
{
    return xtr_storage_write_span(ctx, address, size);
}

static void ok(XtrFrontServiceFault fault)
{
    if (!fault.reason && fault.file == XTR_FILE_OK) return;
    fprintf(stderr, "Race buffers at $%08x: %s\n", (unsigned)fault.address, fault.reason ? fault.reason : "file error");
    exit(1);
}

static void exercise_live(void)
{
    XtrNativeStorage storage;
    CHECK(xtr_storage_create(&storage));
    const XtrMenuMemory m = {&storage, live_span};
    const XtrFrontServiceMemory binding = {m, NULL, NULL};
    XtrFrontServices sdk;
    CHECK(xtr_front_services_open(&sdk, binding, (XtrAssetRoots){0}, NULL, 0, 0));
    XtrCallbackState f = {.a[7] = 0x9f1e00, .d[7] = 0xbeef0000};
    const XtrRaceBuffers h = {m, &f, &sdk};
    xtr_race_display_enter(&f, m);
    CHECK(xtr_menu_read16(m, XTR_RACE_DISPLAY_OWNER) == 1 && f.a[6] == 0xdff000 && f.a[1] == 0x8dd226);
    f.pc = XTR_RACE_BUFFER_ALLOCATE;
    f.d[2] = 5;
    xtr_menu_write32(m, XTR_RACE_DISPLAY_LIST_OR_FLAGS, 0x10002);
    xtr_menu_write32(m, f.a[7], 0x90fb24);
    ok(xtr_race_buffer_step(h));
    const uint32_t low = XTR_FRONT_LOW_START;
    CHECK(f.pc == 0x90fb24 && f.a[7] == 0x9f1e04 && f.d[7] == 0xbeef0063);
    CHECK(f.d[0] == low && f.a[0] == low + 3 && f.n && !f.z);
    CHECK(xtr_menu_read16(m, low + 3) == 0xfade && xtr_menu_read32(m, XTR_RACE_REGISTRY_SUM) == low);

    xtr_menu_write16(m, XTR_RACE_DISPLAY_OWNER, 0xffff);
    uint32_t fast;
    ok(xtr_race_buffer_work(h, 10, true, &fast));
    CHECK(fast == XTR_FRONT_FAST_START && f.d[0] == fast && f.d[7] == 0xbeef0063);
    CHECK(xtr_menu_read16(m, XTR_RACE_DISPLAY_OWNER) == 0xffff);
    CHECK(xtr_menu_read32(m, XTR_RACE_REGISTRY_SUM) == low + fast);
    xtr_menu_write16(m, low + 3, 0);
    const XtrFrontServiceFault bad = xtr_race_buffer_release(h, fast);
    CHECK(bad.reason && bad.address == low && xtr_front_heap_contains(&sdk.heap, fast, 12));
    xtr_menu_write16(m, low + 3, 0xfade);
    ok(xtr_race_buffer_release(h, fast));
    CHECK(f.d[7] == 0xbeef0062 && f.a[1] == fast && f.d[0] == 1);
    CHECK(!xtr_front_heap_contains(&sdk.heap, fast, 12) && xtr_menu_read32(m, XTR_RACE_REGISTRY_SUM) == low);

    uint32_t workspace;
    ok(xtr_race_buffer_reserve_workspace(h, 100, &workspace));
    CHECK(xtr_menu_read32(m, 0x8df1b4) == workspace && xtr_front_heap_contains(&sdk.heap, workspace, 102));
    ok(xtr_race_buffer_release_workspace(h));
    ok(xtr_race_buffer_drain(h));
    CHECK(!xtr_menu_read32(m, XTR_RACE_REGISTRY_SUM) && !xtr_menu_read32(m, XTR_RACE_REGISTRY));
    CHECK(f.d[7] == 0xbeefffff && f.z && !xtr_front_heap_contains(&sdk.heap, low, 5));

    xtr_menu_write32(m, 0xf1b8, 0xffffe000);
    xtr_race_display_arm(&f, m);
    CHECK(xtr_menu_read32(m, XTR_RACE_DISPLAY_LIST_OR_FLAGS) == 0x91fa3e);
    CHECK(xtr_menu_read16(m, 0x91fa40) == 0xffff && xtr_menu_read16(m, 0x91fa44) == 0xe000);
    CHECK(xtr_menu_read16(m, 0x91fa6c) == 0xff40 && f.x);
    xtr_race_display_leave(&f, m);
    CHECK(xtr_menu_read16(m, XTR_RACE_DISPLAY_OWNER) == 0xffff && f.n && f.x);

    /* A stale arena record is fatal. Do not continue freeing later slots. */
    uint32_t first, second;
    ok(xtr_race_buffer_work(h, 15, false, &first));
    ok(xtr_race_buffer_work(h, 15, false, &second));
    CHECK(xtr_front_heap_release(&sdk.heap, &f, first, 17) == XTR_FRONT_HEAP_OK);
    const XtrFrontServiceFault rejected = xtr_race_buffer_drain(h);
    CHECK(rejected.reason && xtr_front_heap_contains(&sdk.heap, second, 17));
    CHECK(xtr_menu_read32(m, XTR_RACE_REGISTRY + 8) == second);
    xtr_front_services_close(&sdk);
    xtr_storage_destroy(&storage);
}

int main(void)
{
    Fixture f = {.next = 16};
    XtrRaceHeap heap = {f.entries, f.sum, &f, allocate, release, memory};
    XtrRaceHeapResult row = xtr_race_heap_allocate(&heap, 5, 0x10002);
    if (row.status != XTR_RACE_HEAP_OK || row.address != 16 || row.slot || f.flags != 0x10002 ||
        f.bytes[19] != 0xfa || f.bytes[20] != 0xde || f.sum[3] != 16)
        return EXIT_FAILURE;
    row = xtr_race_heap_allocate(&heap, 2, 0);
    if (row.status != XTR_RACE_HEAP_OK || row.slot != 1 || row.address != 21)
        return EXIT_FAILURE;
    f.bytes[20] = 0;
    if (xtr_race_heap_release(&heap, 21).status != XTR_RACE_HEAP_GUARD || f.releases)
        return EXIT_FAILURE;
    f.bytes[20] = 0xde;
    ++f.sum[3];
    if (xtr_race_heap_release_all(&heap).status != XTR_RACE_HEAP_SUM || f.releases)
        return EXIT_FAILURE;
    --f.sum[3];
    if (xtr_race_heap_release(&heap, 24).status != XTR_RACE_HEAP_UNKNOWN ||
        xtr_race_heap_release(&heap, 0).status != XTR_RACE_HEAP_EMPTY ||
        xtr_race_heap_release(&heap, 16).status != XTR_RACE_HEAP_OK ||
        f.releases != 1 || f.released[0] != 16 || f.sum[3] != 21)
        return EXIT_FAILURE;
    f.fail = 1;
    if (xtr_race_heap_allocate(&heap, 3, 0).status != XTR_RACE_HEAP_NO_MEMORY ||
        xtr_race_heap_validate(&heap).status != XTR_RACE_HEAP_OK || f.sum[3] != 21)
        return EXIT_FAILURE;
    f.fail = 0;
    row = xtr_race_heap_allocate(&heap, 3, 0);
    if (row.slot != 0 || row.address != 23)
        return EXIT_FAILURE;
    for (unsigned i = 2; i < XTR_RACE_HEAP_SLOTS; ++i)
        if (xtr_race_heap_allocate(&heap, 2, 0).slot != i)
            return EXIT_FAILURE;
    if (xtr_race_heap_allocate(&heap, 2, 0).status != XTR_RACE_HEAP_FULL ||
        xtr_race_heap_release_all(&heap).status != XTR_RACE_HEAP_OK ||
        xtr_race_heap_validate(&heap).status != XTR_RACE_HEAP_OK ||
        f.releases != XTR_RACE_HEAP_SLOTS + 1 || f.released[1] != 23 || f.released[2] != 21)
        return EXIT_FAILURE;
    for (unsigned i = 0; i < sizeof f.entries; ++i)
        if (f.entries[i])
            return EXIT_FAILURE;
    exercise_live();
    return EXIT_SUCCESS;
}
