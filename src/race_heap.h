#ifndef XTR_RACE_HEAP_H
#define XTR_RACE_HEAP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_RACE_HEAP_SLOTS = 100, XTR_RACE_HEAP_BYTES = 8 * XTR_RACE_HEAP_SLOTS };

typedef struct {
    uint8_t *entries;
    uint8_t *address_sum;
    void *context;
    uint32_t (*allocate)(void *, uint32_t bytes, uint32_t flags);
    bool (*release)(void *, uint32_t address, uint32_t bytes);
    uint8_t *(*memory)(void *, uint32_t address, uint32_t bytes);
} XtrRaceHeap;

typedef enum {
    XTR_RACE_HEAP_OK, XTR_RACE_HEAP_EMPTY, XTR_RACE_HEAP_FULL, XTR_RACE_HEAP_NO_MEMORY,
    XTR_RACE_HEAP_BAD_ENTRY, XTR_RACE_HEAP_GUARD, XTR_RACE_HEAP_SUM, XTR_RACE_HEAP_UNKNOWN,
    XTR_RACE_HEAP_RELEASE_FAILED,
} XtrRaceHeapStatus;

typedef struct {
    XtrRaceHeapStatus status;
    uint32_t address;
    unsigned slot;
} XtrRaceHeapResult;

XtrRaceHeapResult xtr_race_heap_allocate(XtrRaceHeap *heap, uint32_t bytes, uint32_t flags);
XtrRaceHeapResult xtr_race_heap_validate(const XtrRaceHeap *heap);
XtrRaceHeapResult xtr_race_heap_release(XtrRaceHeap *heap, uint32_t address);
XtrRaceHeapResult xtr_race_heap_release_all(XtrRaceHeap *heap);

#ifdef __cplusplus
}
#endif

#endif
