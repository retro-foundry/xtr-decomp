#include "asset_arena.h"
#include "native_storage.h"

#include <stdlib.h>
#include <string.h>

/* A sorted partition of an asset pool. Free spans have a zero payload.
 * Occupied spans keep both the requested length and the rounded extent. */
typedef struct XtrArenaRegion {
    uint32_t base, span, payload;
} XtrArenaRegion;

static uint32_t aligned(uint32_t size)
{
    return size <= XTR_RACE_END ? (size + 7u) & ~7u : 0;
}

static bool grow(XtrAssetArena *arena, size_t extra)
{
    if (extra <= arena->capacity - arena->count) return true;
    const size_t need = arena->count + extra;
    const size_t max_count = SIZE_MAX / sizeof(XtrArenaRegion);
    if (need > max_count) return false;
    size_t capacity = arena->capacity <= max_count / 2 ? arena->capacity * 2 : max_count;
    if (capacity < need) capacity = need;
    XtrArenaRegion *regions = realloc(arena->regions, capacity * sizeof(*regions));
    if (!regions) return false;
    arena->regions = regions;
    arena->capacity = capacity;
    return true;
}

bool xtr_asset_arena_init(XtrAssetArena *arena, uint32_t begin, uint32_t end)
{
    *arena = (XtrAssetArena){0};
    if (begin < 8 || begin >= end || end > XTR_RACE_END || (begin | end) & 7u || !grow(arena, 1))
        return false;
    arena->head = begin - 8;
    arena->regions[arena->count++] = (XtrArenaRegion){begin, end - begin, 0};
    return true;
}

void xtr_asset_arena_destroy(XtrAssetArena *arena)
{
    free(arena->regions);
    *arena = (XtrAssetArena){0};
}

uint32_t xtr_asset_arena_largest(const XtrAssetArena *arena)
{
    uint32_t largest = 0;
    for (size_t i = 0; i < arena->count; ++i)
        if (!arena->regions[i].payload && arena->regions[i].span > largest)
            largest = arena->regions[i].span;
    return largest;
}

static size_t lower_bound(const XtrAssetArena *arena, uint32_t base)
{
    size_t left = 0, right = arena->count;
    while (left < right) {
        const size_t middle = left + (right - left) / 2;
        if (arena->regions[middle].base < base) left = middle + 1;
        else right = middle;
    }
    return left;
}

bool xtr_asset_arena_contains(const XtrAssetArena *arena, uint32_t base, size_t payload)
{
    const size_t i = lower_bound(arena, base);
    return i < arena->count && arena->regions[i].base == base &&
           arena->regions[i].payload && payload <= arena->regions[i].payload;
}

static XtrArenaStatus occupy(XtrAssetArena *arena, size_t index, uint32_t base, uint32_t size, uint32_t requested)
{
    const XtrArenaRegion free_region = arena->regions[index];
    const uint32_t before = base - free_region.base, after = free_region.span - before - size;
    const size_t extra = (size_t)(before != 0) + (after != 0);
    if (!grow(arena, extra)) return XTR_ARENA_NO_MEMORY;
    XtrArenaRegion *const row = arena->regions + index;
    memmove(row + extra + 1, row + 1, (arena->count - index - 1) * sizeof(*row));
    size_t used = 0;
    if (before) row[used++] = (XtrArenaRegion){free_region.base, before, 0};
    row[used++] = (XtrArenaRegion){base, size, requested};
    if (after) row[used] = (XtrArenaRegion){base + size, after, 0};
    arena->count += extra;
    return XTR_ARENA_OK;
}

XtrArenaStatus xtr_asset_arena_claim(XtrAssetArena *arena, uint32_t base, uint32_t size)
{
    if (!size || ((base | size) & 7u)) return XTR_ARENA_NO_SPACE;
    size_t i = lower_bound(arena, base);
    if (i == arena->count || arena->regions[i].base != base) {
        if (!i) return XTR_ARENA_NO_SPACE;
        --i;
    }
    const XtrArenaRegion region = arena->regions[i];
    if (region.payload || size > region.span || base - region.base > region.span - size)
        return XTR_ARENA_NO_SPACE;
    return occupy(arena, i, base, size, size);
}

XtrArenaStatus xtr_asset_arena_allocate(XtrAssetArena *arena, uint32_t requested, bool reverse,
                                        XtrArenaAllocation *out)
{
    const uint32_t size = aligned(requested);
    if (!size) return XTR_ARENA_NO_SPACE;
    size_t selected = arena->count;
    uint32_t previous = arena->head, last_free = arena->head;
    for (size_t i = 0; i < arena->count; ++i) {
        const XtrArenaRegion region = arena->regions[i];
        if (region.payload) continue;
        if (region.span >= size) {
            selected = i;
            previous = last_free;
            if (!reverse) break;
        }
        last_free = region.base;
    }
    if (selected == arena->count) return XTR_ARENA_NO_SPACE;
    const XtrArenaRegion region = arena->regions[selected];
    const uint32_t base = reverse ? region.base + region.span - size : region.base;
    const XtrArenaStatus status = occupy(arena, selected, base, size, requested);
    if (status == XTR_ARENA_OK) *out = (XtrArenaAllocation){base, previous};
    return status;
}

XtrArenaStatus xtr_asset_arena_release(XtrAssetArena *arena, uint32_t base, uint32_t size, XtrArenaRelease *out)
{
    const size_t i = lower_bound(arena, base);
    if (i == arena->count) return XTR_ARENA_UNKNOWN;
    XtrArenaRegion *const regions = arena->regions;
    const XtrArenaRegion allocated = regions[i];
    if (allocated.base != base || !allocated.payload || aligned(size) != allocated.span)
        return XTR_ARENA_UNKNOWN;

    XtrArenaRelease result = { .base = base, .size = allocated.span };
    size_t first = i, last = i;
    if (i && !regions[i - 1].payload) {
        first = i - 1;
        result.base = regions[first].base;
        result.left_size = regions[first].span;
    }
    /* The caller's compatibility flags depend on the next free span even
     * when another live allocation prevents it from joining this one. */
    for (size_t k = i + 1; k < arena->count; ++k)
        if (!regions[k].payload) {
            result.next_base = regions[k].base;
            result.next_size = regions[k].span;
            if (k == i + 1) last = k;
            break;
        }
    regions[first] = (XtrArenaRegion){result.base, result.left_size + allocated.span +
                                     (last != i ? result.next_size : 0), 0};
    memmove(regions + first + 1, regions + last + 1, (arena->count - last - 1) * sizeof(*regions));
    arena->count -= last - first;
    *out = result;
    return XTR_ARENA_OK;
}
