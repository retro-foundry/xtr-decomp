#include "race_heap.h"

#include <assert.h>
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

static void release(void *context, uint32_t address, uint32_t bytes)
{
    Fixture *f = context;
    assert(bytes >= 2);
    assert(f->releases < XTR_RACE_HEAP_SLOTS + 1);
    f->released[f->releases++] = address;
}

static uint8_t *memory(void *context, uint32_t address, uint32_t bytes)
{
    Fixture *f = context;
    assert(address > 0 && address + bytes <= sizeof f->bytes);
    return f->bytes + address;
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
    return EXIT_SUCCESS;
}
