#ifndef XTR_NATIVE_STORAGE_H
#define XTR_NATIVE_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_LOW_END = 0x200000,
    XTR_RACE_END = 0xa00000,
    XTR_SOUND_MAILBOX = XTR_RACE_END,
    XTR_DATA_PAGE = 4096,
    XTR_STORAGE_END = XTR_SOUND_MAILBOX + XTR_DATA_PAGE,
};

/* The offsets are part of the bundled data layout, not a simulated bus.
 * Keep the three owners separate so renderer/asset spans cannot spill into
 * their neighbours. Each region remains at a stable host address. */
typedef struct {
    uint8_t *front, *race, *sound;
} XtrNativeStorage;

bool xtr_storage_create(XtrNativeStorage *storage);
void xtr_storage_destroy(XtrNativeStorage *storage);

static inline const uint8_t *xtr_storage_read_span(const XtrNativeStorage *storage,
                                                  uint32_t offset, uint64_t length)
{
    if (offset < XTR_LOW_END)
        return storage->front && length <= XTR_LOW_END - offset ? storage->front + offset : NULL;
    if (offset < XTR_RACE_END)
        return storage->race && length <= XTR_RACE_END - offset ? storage->race + (offset - XTR_LOW_END) : NULL;
    if (offset < XTR_STORAGE_END)
        return storage->sound && length <= XTR_STORAGE_END - offset ? storage->sound + (offset - XTR_SOUND_MAILBOX) : NULL;
    return NULL;
}

static inline uint8_t *xtr_storage_write_span(XtrNativeStorage *storage,
                                             uint32_t offset, uint64_t length)
{
    return (uint8_t *)xtr_storage_read_span(storage, offset, length);
}

bool xtr_storage_load(XtrNativeStorage *storage, uint32_t offset, const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
#endif
