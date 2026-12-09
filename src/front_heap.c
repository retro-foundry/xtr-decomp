#include "front_heap.h"
#include "menu_ram.h"

enum { POOL_LOW = 2, REVERSE = 0x40000, ALLOWED_FLAGS = 0x50003 };

bool xtr_front_heap_init(XtrFrontHeap *heap)
{
    *heap = (XtrFrontHeap){0};
    if (!xtr_asset_arena_init(&heap->low, XTR_FRONT_LOW_START, XTR_FRONT_LOW_END)) return false;
    if (xtr_asset_arena_init(&heap->fast, XTR_FRONT_FAST_START, XTR_FRONT_FAST_END)) return true;
    xtr_asset_arena_destroy(&heap->low);
    return false;
}

void xtr_front_heap_destroy(XtrFrontHeap *heap)
{
    xtr_asset_arena_destroy(&heap->fast);
    xtr_asset_arena_destroy(&heap->low);
}

XtrFrontHeapStatus xtr_front_heap_claim(XtrFrontHeap *heap, bool low, uint32_t address, uint32_t bytes)
{
    const XtrArenaStatus status = xtr_asset_arena_claim(low ? &heap->low : &heap->fast, address, bytes);
    if (status == XTR_ARENA_OK) return XTR_FRONT_HEAP_OK;
    return status == XTR_ARENA_NO_MEMORY ? XTR_FRONT_HEAP_NO_MEMORY : XTR_FRONT_HEAP_EXHAUSTED;
}

uint32_t xtr_front_heap_largest_fast(const XtrFrontHeap *heap)
{
    return xtr_asset_arena_largest(&heap->fast);
}

bool xtr_front_heap_contains(const XtrFrontHeap *heap, uint32_t address, size_t bytes)
{
    return xtr_asset_arena_contains(address < XTR_FRONT_LOW_END ? &heap->low : &heap->fast, address, bytes);
}

/* Preserve the WHDLoad allocation hook: it clears only complete
 * requested longs, not the rounded extent, even without MEMF_CLEAR. */
XtrFrontHeapStatus xtr_front_heap_allocate(XtrFrontHeap *heap, XtrMenuMemory m,
                                           XtrCallbackState *f, bool recoverable)
{
    const uint32_t flags = f->d[1], requested = f->d[0];
    if (flags & ~(uint32_t)ALLOWED_FLAGS) return XTR_FRONT_HEAP_UNSUPPORTED_FLAGS;
    XtrAssetArena *arena = flags & POOL_LOW ? &heap->low : &heap->fast;
    XtrArenaAllocation allocation;
    const XtrArenaStatus status = xtr_asset_arena_allocate(arena, requested, (flags & REVERSE) != 0, &allocation);
    if (status == XTR_ARENA_NO_MEMORY) return XTR_FRONT_HEAP_NO_MEMORY;
    if (status != XTR_ARENA_OK) {
        if (!recoverable) return XTR_FRONT_HEAP_EXHAUSTED;
        f->d[0] = 0;
        xtr_callback_test(f, 32, 0);
        return XTR_FRONT_HEAP_OK;
    }
    const uint32_t clear = requested & ~3u;
    for (uint32_t offset = 0; offset < clear; offset += 4)
        xtr_menu_write32(m, allocation.base + offset, 0);
    f->a[0] = clear ? allocation.base + clear : requested;
    f->a[1] = allocation.previous_free;
    f->d[1] = 0;
    f->x = 0;
    f->d[0] = allocation.base;
    xtr_callback_test(f, 32, allocation.base);
    return XTR_FRONT_HEAP_OK;
}

XtrFrontHeapStatus xtr_front_heap_allocate_track(XtrFrontHeap *heap, XtrMenuMemory m,
                                                 XtrCoursePool pool, uint32_t bytes, uint32_t *address)
{
    XtrCallbackState request = {0};
    request.d[0] = bytes;
    request.d[1] = pool == XTR_COURSE_REVERSE_FAST ? REVERSE : pool == XTR_COURSE_SAMPLES ? POOL_LOW : 0;
    const XtrFrontHeapStatus status = xtr_front_heap_allocate(heap, m, &request, true);
    *address = status == XTR_FRONT_HEAP_OK ? request.d[0] : 0;
    return status;
}

/* Preserve the return words from the chunk coalescer. They describe
 * the original free span and must not be used to infer a live pointer. */
XtrFrontHeapStatus xtr_front_heap_release(XtrFrontHeap *heap, XtrCallbackState *f,
                                          uint32_t address, uint32_t bytes)
{
    f->a[1] = address;
    f->d[0] = bytes;
    XtrAssetArena *arena = address < XTR_FRONT_LOW_END ? &heap->low : &heap->fast;
    XtrArenaRelease released;
    if (xtr_asset_arena_release(arena, address, bytes, &released) != XTR_ARENA_OK)
        return XTR_FRONT_HEAP_BAD_RELEASE;
    uint32_t total = released.size;
    if (released.left_size) total = xtr_callback_sum(f, 32, released.left_size, released.size, false);
    f->d[0] = released.size;
    f->a[0] = arena->head;
    f->a[1] = released.base;
    if (!released.next_base) {
        f->d[1] = 0;
        xtr_callback_test(f, 32, 0);
    } else {
        f->d[1] = released.base + total;
        xtr_callback_compare(f, 32, f->d[1], released.next_base);
        if (f->z) {
            f->d[1] = released.next_size;
            xtr_callback_sum(f, 32, total, released.next_size, false);
        }
    }
    return XTR_FRONT_HEAP_OK;
}

XtrFrontHeapStatus xtr_front_heap_release_race_image(XtrFrontHeap *heap, XtrCallbackState *f)
{
    if (f->d[4] >= XTR_FRONT_LOW_END) return XTR_FRONT_HEAP_BAD_RELEASE;
    const XtrFrontHeapStatus status = xtr_front_heap_release(heap, f, f->d[4], f->d[7]);
    if (status != XTR_FRONT_HEAP_OK) return status;
    /* The canonical Fast pages stay reserved between race launches. */
    return xtr_asset_arena_contains(&heap->fast, f->d[5], f->d[6]) ? XTR_FRONT_HEAP_OK : XTR_FRONT_HEAP_NO_FAST_IMAGE;
}
