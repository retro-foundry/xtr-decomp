#ifndef XTR_ASSET_ARENA_H
#define XTR_ASSET_ARENA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct XtrArenaRegion;
typedef struct {
    struct XtrArenaRegion *regions;
    size_t count, capacity;
    uint32_t head;
} XtrAssetArena;

typedef enum {
    XTR_ARENA_OK, XTR_ARENA_NO_SPACE, XTR_ARENA_NO_MEMORY, XTR_ARENA_UNKNOWN,
} XtrArenaStatus;

typedef struct { uint32_t base, previous_free; } XtrArenaAllocation;
typedef struct {
    uint32_t base, size, left_size, next_base, next_size;
} XtrArenaRelease;

bool xtr_asset_arena_init(XtrAssetArena *arena, uint32_t begin, uint32_t end);
void xtr_asset_arena_destroy(XtrAssetArena *arena);
uint32_t xtr_asset_arena_largest(const XtrAssetArena *arena);
bool xtr_asset_arena_contains(const XtrAssetArena *arena, uint32_t base, size_t payload);
XtrArenaStatus xtr_asset_arena_claim(XtrAssetArena *arena, uint32_t base, uint32_t size);
XtrArenaStatus xtr_asset_arena_allocate(XtrAssetArena *arena, uint32_t size, bool reverse, XtrArenaAllocation *out);
XtrArenaStatus xtr_asset_arena_release(XtrAssetArena *arena, uint32_t base, uint32_t size, XtrArenaRelease *out);

#ifdef __cplusplus
}
#endif
#endif
