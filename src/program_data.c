#include "program_data.h"
#include "native_storage.h"

#include <string.h>

static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

XtrProgramStatus xtr_program_parse(XtrProgramData *out, const uint8_t *bytes, size_t length)
{
    if (!bytes || length < 16 || memcmp(bytes, "XTRP", 4) || word(bytes + 4) != 1)
        return XTR_PROGRAM_HEADER;
    const uint32_t count = word(bytes + 12);
    if (!count || count > XTR_HUNK_LIMIT) return XTR_PROGRAM_COUNT;
    XtrProgramData image = { .bytes = bytes, .entry = word(bytes + 8), .count = count };
    size_t offset = 16;
    for (uint32_t i = 0; i < count; ++i) {
        if (length - offset < 16) return XTR_PROGRAM_TRUNCATED;
        const uint32_t start = word(bytes + offset), size = word(bytes + offset + 4);
        const uint32_t allocation = word(bytes + offset + 8);
        if (((start | size) & 3u) || size < 12 || size != allocation ||
            start > XTR_RACE_END || size > XTR_RACE_END - start || size > length - offset - 8)
            return XTR_PROGRAM_SPAN;
        for (uint32_t j = 0; j < i; ++j) {
            const XtrProgramHunk prior = image.hunks[j];
            if (start < prior.start + prior.size && prior.start < start + size)
                return XTR_PROGRAM_OVERLAP;
        }
        image.hunks[i] = (XtrProgramHunk){ start, size, offset + 8 };
        offset += 8u + size;
    }
    if (offset != length || image.entry != image.hunks[0].start + 8)
        return XTR_PROGRAM_ENTRY;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t next = i + 1 < count ? (image.hunks[i + 1].start + 4) / 4 : 0;
        if (word(bytes + image.hunks[i].offset + 4) != next) return XTR_PROGRAM_LINK;
    }
    *out = image;
    return XTR_PROGRAM_OK;
}

XtrProgramStatus xtr_program_check_pools(const XtrProgramData *image, const XtrProgramPool *pools, size_t count)
{
    for (uint32_t i = 0; i < image->count; ++i) {
        const XtrProgramHunk hunk = image->hunks[i];
        bool in_pool = false;
        for (size_t j = 0; j < count; ++j) {
            const XtrProgramPool pool = pools[j];
            if (hunk.start >= pool.base && hunk.size <= pool.size &&
                hunk.start - pool.base <= pool.size - hunk.size) {
                in_pool = true;
                break;
            }
        }
        if (!in_pool) return XTR_PROGRAM_OUTSIDE_POOL;
    }
    return XTR_PROGRAM_OK;
}

XtrProgramStatus xtr_program_install(const XtrProgramData *image, XtrProgramTarget target)
{
    /* Preflight all destinations before exposing any part of the image. */
    for (uint32_t i = 0; i < image->count; ++i) {
        const XtrProgramHunk hunk = image->hunks[i];
        if (!target.contains(target.context, hunk.start, hunk.size))
            return XTR_PROGRAM_UNMAPPED;
    }
    for (uint32_t i = 0; i < image->count; ++i) {
        const XtrProgramHunk hunk = image->hunks[i];
        if (!target.copy(target.context, hunk.start, image->bytes + hunk.offset, hunk.size))
            return XTR_PROGRAM_INSTALL_FAILED;
    }
    return XTR_PROGRAM_OK;
}

const char *xtr_program_error(XtrProgramStatus status)
{
    switch (status) {
    case XTR_PROGRAM_OK: return NULL;
    case XTR_PROGRAM_HEADER: return "Invalid XTR program image header";
    case XTR_PROGRAM_COUNT: return "Invalid XTR program Hunk count";
    case XTR_PROGRAM_TRUNCATED: return "Truncated XTR program Hunk";
    case XTR_PROGRAM_SPAN: return "Invalid XTR program Hunk span";
    case XTR_PROGRAM_OVERLAP: return "Overlapping XTR program Hunks";
    case XTR_PROGRAM_ENTRY: return "Unexpected XTR program trailing data or entry";
    case XTR_PROGRAM_LINK: return "Invalid XTR program SegList link";
    case XTR_PROGRAM_OUTSIDE_POOL: return "XTR program Hunk lies outside its reserved pools";
    case XTR_PROGRAM_UNMAPPED: return "Unmapped XTR program Hunk destination";
    case XTR_PROGRAM_INSTALL_FAILED: return "Couldn't install XTR program Hunk";
    }
    return "Unknown XTR program image error";
}
