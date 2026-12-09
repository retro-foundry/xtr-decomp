#ifndef XTR_FRONT_HEAP_H
#define XTR_FRONT_HEAP_H

#include "asset_arena.h"
#include "course_service.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_FRONT_EXEC_BASE = 0x86a000,
    XTR_FRONT_LOW_START = 0xf158, XTR_FRONT_LOW_END = 0x1f0000,
    XTR_FRONT_FAST_START = 0x886d10, XTR_FRONT_FAST_END = 0x9f1000,
};

typedef struct { XtrAssetArena low, fast; } XtrFrontHeap;

typedef enum {
    XTR_FRONT_HEAP_OK, XTR_FRONT_HEAP_UNSUPPORTED_FLAGS, XTR_FRONT_HEAP_EXHAUSTED,
    XTR_FRONT_HEAP_NO_MEMORY, XTR_FRONT_HEAP_BAD_RELEASE, XTR_FRONT_HEAP_NO_FAST_IMAGE,
} XtrFrontHeapStatus;

bool xtr_front_heap_init(XtrFrontHeap *heap);
void xtr_front_heap_destroy(XtrFrontHeap *heap);
XtrFrontHeapStatus xtr_front_heap_claim(XtrFrontHeap *heap, bool low, uint32_t address, uint32_t bytes);
uint32_t xtr_front_heap_largest_fast(const XtrFrontHeap *heap);
bool xtr_front_heap_contains(const XtrFrontHeap *heap, uint32_t address, size_t bytes);
XtrFrontHeapStatus xtr_front_heap_allocate(XtrFrontHeap *heap, XtrMenuMemory memory,
                                           XtrCallbackState *frame, bool recoverable);
XtrFrontHeapStatus xtr_front_heap_allocate_track(XtrFrontHeap *heap, XtrMenuMemory memory,
                                                 XtrCoursePool pool, uint32_t bytes, uint32_t *address);
XtrFrontHeapStatus xtr_front_heap_release(XtrFrontHeap *heap, XtrCallbackState *frame,
                                          uint32_t address, uint32_t bytes);
XtrFrontHeapStatus xtr_front_heap_release_race_image(XtrFrontHeap *heap, XtrCallbackState *frame);

#ifdef __cplusplus
}
#endif
#endif
