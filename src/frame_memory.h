#ifndef XTR_FRAME_MEMORY_H
#define XTR_FRAME_MEMORY_H

#include <stdint.h>
#include <stdlib.h>
#ifdef _WIN32
#include <malloc.h>
#endif

enum { XTR_CACHE_LINE = 64 };

/* GPU uploads and the software renderer use visible widths separately
   from these padded byte pitches. */
static inline size_t xtr_cache_pitch(size_t bytes)
{
    return (bytes + (XTR_CACHE_LINE - 1u)) & ~(size_t)(XTR_CACHE_LINE - 1u);
}

static inline void *xtr_frame_alloc(size_t bytes)
{
    if (!bytes || bytes > SIZE_MAX - (XTR_CACHE_LINE - 1u)) return NULL;
#ifdef _WIN32
    return _aligned_malloc(bytes, XTR_CACHE_LINE);
#else
    return aligned_alloc(XTR_CACHE_LINE, xtr_cache_pitch(bytes));
#endif
}

static inline void xtr_frame_free(void *buffer)
{
#ifdef _WIN32
    _aligned_free(buffer);
#else
    free(buffer);
#endif
}

#endif
