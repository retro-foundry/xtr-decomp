#include "native_storage.h"

#include <stdlib.h>
#include <string.h>

bool xtr_storage_create(XtrNativeStorage *storage)
{
    *storage = (XtrNativeStorage) {
        calloc(XTR_LOW_END, 1),
        calloc(XTR_RACE_END - XTR_LOW_END, 1),
        calloc(XTR_STORAGE_END - XTR_SOUND_MAILBOX, 1),
    };
    if (storage->front && storage->race && storage->sound)
        return true;
    xtr_storage_destroy(storage);
    return false;
}

void xtr_storage_destroy(XtrNativeStorage *storage)
{
    free(storage->front);
    free(storage->race);
    free(storage->sound);
    *storage = (XtrNativeStorage){0};
}

bool xtr_storage_load(XtrNativeStorage *storage, uint32_t offset, const uint8_t *data, size_t size)
{
    if (offset > XTR_STORAGE_END || size > XTR_STORAGE_END - offset)
        return false;
    while (size) {
        size_t span_end = offset < XTR_LOW_END ? XTR_LOW_END :
                          offset < XTR_RACE_END ? XTR_RACE_END : XTR_STORAGE_END;
        size_t bytes = span_end - offset;
        if (bytes > size) bytes = size;
        uint8_t *dest = xtr_storage_write_span(storage, offset, bytes);
        if (!dest) return false;
        memcpy(dest, data, bytes);
        offset += (uint32_t)bytes;
        data += bytes;
        size -= bytes;
    }
    return true;
}
