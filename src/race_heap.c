#include "race_heap.h"

enum { GUARD = 0xfade };

/* Packed entries remaining in the original Race data layout. */
static uint32_t read_long(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void write_long(uint8_t *p, uint32_t word)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(word >> ((3u - i) * 8));
}

static uint8_t *entry(const XtrRaceHeap *heap, unsigned slot)
{
    return heap->entries + slot * 8u;
}

static XtrRaceHeapResult result(XtrRaceHeapStatus status, uint32_t address, unsigned slot)
{
    return (XtrRaceHeapResult){status, address, slot};
}

XtrRaceHeapResult xtr_race_heap_allocate(XtrRaceHeap *heap, uint32_t bytes, uint32_t flags)
{
    /* $8ddd7e: first free registry slot, exact AllocMem byte count,
     * and an unaligned-safe marker in the reserved final word. */
    if (bytes < 2)
        return result(XTR_RACE_HEAP_BAD_ENTRY, bytes, XTR_RACE_HEAP_SLOTS);
    unsigned slot = 0;
    while (slot < XTR_RACE_HEAP_SLOTS && read_long(entry(heap, slot)))
        ++slot;
    if (slot == XTR_RACE_HEAP_SLOTS)
        return result(XTR_RACE_HEAP_FULL, 0, slot);
    const uint32_t address = heap->allocate(heap->context, bytes, flags);
    if (!address)
        return result(XTR_RACE_HEAP_NO_MEMORY, bytes, slot);
    uint8_t *guard = heap->memory(heap->context, address + bytes - 2, 2);
    guard[0] = (uint8_t)(GUARD >> 8);
    guard[1] = (uint8_t)GUARD;
    uint8_t *p = entry(heap, slot);
    write_long(p, address);
    write_long(p + 4, bytes);
    write_long(heap->address_sum, read_long(heap->address_sum) + address);
    return result(XTR_RACE_HEAP_OK, address, slot);
}

XtrRaceHeapResult xtr_race_heap_validate(const XtrRaceHeap *heap)
{
    /* $8ddf54: checks both the markers and the wrapping sum of pointers.
     * The native port reports the same bad-heap cases without a trap. */
    uint32_t sum = 0;
    for (unsigned i = 0; i < XTR_RACE_HEAP_SLOTS; ++i) {
        const uint8_t *p = entry(heap, i);
        const uint32_t address = read_long(p), bytes = read_long(p + 4);
        if (!address && !bytes)
            continue;
        if (!address || bytes < 2 || (uint64_t)address + bytes > UINT64_C(0x100000000))
            return result(XTR_RACE_HEAP_BAD_ENTRY, address, i);
        const uint8_t *guard = heap->memory(heap->context, address + bytes - 2, 2);
        if (guard[0] != (GUARD >> 8) || guard[1] != (uint8_t)GUARD)
            return result(XTR_RACE_HEAP_GUARD, address, i);
        sum += address;
    }
    return result(sum == read_long(heap->address_sum) ? XTR_RACE_HEAP_OK : XTR_RACE_HEAP_SUM,
                  sum, XTR_RACE_HEAP_SLOTS);
}

static bool release_slot(XtrRaceHeap *heap, uint8_t *p, uint32_t address)
{
    const uint32_t bytes = read_long(p + 4);
    write_long(p, 0);
    write_long(p + 4, 0);
    return heap->release(heap->context, address, bytes);
}

XtrRaceHeapResult xtr_race_heap_release(XtrRaceHeap *heap, uint32_t address)
{
    const XtrRaceHeapResult checked = xtr_race_heap_validate(heap);
    if (checked.status != XTR_RACE_HEAP_OK)
        return checked;
    /* $8dde60: scan for the exact base, including the original null
     * match on an empty slot. */
    for (unsigned slot = 0; slot < XTR_RACE_HEAP_SLOTS; ++slot) {
        uint8_t *p = entry(heap, slot);
        if (read_long(p) != address)
            continue;
        if (!address)
            return result(XTR_RACE_HEAP_EMPTY, 0, slot);
        if (!release_slot(heap, p, address))
            return result(XTR_RACE_HEAP_RELEASE_FAILED, address, slot);
        write_long(heap->address_sum, read_long(heap->address_sum) - address);
        return result(XTR_RACE_HEAP_OK, address, slot);
    }
    return result(XTR_RACE_HEAP_UNKNOWN, address, XTR_RACE_HEAP_SLOTS);
}

XtrRaceHeapResult xtr_race_heap_release_all(XtrRaceHeap *heap)
{
    const XtrRaceHeapResult checked = xtr_race_heap_validate(heap);
    if (checked.status != XTR_RACE_HEAP_OK)
        return checked;
    /* $8ddefe: release by registry order, not allocation address. */
    for (unsigned slot = 0; slot < XTR_RACE_HEAP_SLOTS; ++slot) {
        uint8_t *p = entry(heap, slot);
        const uint32_t address = read_long(p);
        if (address && !release_slot(heap, p, address))
            return result(XTR_RACE_HEAP_RELEASE_FAILED, address, slot);
    }
    write_long(heap->address_sum, 0);
    return result(XTR_RACE_HEAP_OK, 0, XTR_RACE_HEAP_SLOTS);
}
