#include "game_images.h"

#include <string.h>

enum {
    FRONTEND_HUNKS = 17, FRONTEND_FILE_LIMIT = 0xa00000,
    RACE_HUNKS = 8, RACE_FILE_LIMIT = 0x80000,
};

static const XtrProgramPool race_pools[] = {
    {XTR_RACE_LOW_BASE, XTR_RACE_LOW_BYTES}, {XTR_RACE_FAST_BASE, XTR_RACE_FAST_BYTES},
};

static bool mapped(void *context, uint32_t base, uint32_t size)
{
    /* A relocated Hunk may cross the low/fast split. Each storage region
       it touches has to exist before the first Hunk is copied. */
    XtrNativeStorage *storage = context;
    uint32_t split = size;
    if (base < XTR_LOW_END && split > XTR_LOW_END - base) split = XTR_LOW_END - base;
    return xtr_storage_write_span(storage, base, split) &&
           (split == size || xtr_storage_write_span(storage, base + split, size - split));
}

static bool copy(void *context, uint32_t base, const uint8_t *bytes, uint32_t size)
{
    return xtr_storage_load(context, base, bytes, size);
}

static const char *install(XtrNativeStorage *storage, const XtrProgramData *data)
{
    const XtrProgramTarget target = {storage, mapped, copy};
    return xtr_program_error(xtr_program_install(data, target));
}

XtrImageFault xtr_front_image_install(XtrNativeStorage *storage, const char *path)
{
    XtrAssetFile file;
    const XtrFileStatus status = xtr_file_read_bounded(path, FRONTEND_FILE_LIMIT, &file);
    if (status != XTR_FILE_OK)
        return (XtrImageFault){status == XTR_FILE_BAD_SIZE ? "Invalid FrontEnd program size" : NULL, status};
    XtrProgramData data;
    const char *reason = xtr_program_error(xtr_program_parse(&data, file.bytes, file.size));
    if (!reason) {
        if (data.entry != XTR_FRONT_IMAGE_ENTRY || data.count != FRONTEND_HUNKS)
            reason = "Expected the original XTR FrontEnd layout";
        else
            reason = install(storage, &data);
    }
    xtr_asset_file_destroy(&file);
    return (XtrImageFault){.reason = reason};
}

void xtr_front_use_loader_data(XtrMenuMemory memory)
{
    /* The retained CD slave data sites from the FrontEnd cold-init
       witness. These are filenames and a loader table, not instructions. */
    static const uint8_t objects[10] = "Objects/";
    static const uint8_t backgrounds[14] = "Backgrounds/";
    static const uint8_t table[30] = {
        0, 0x91, 0x21, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
        9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    };
    memcpy(memory.span(memory.context, 0x9fb960, sizeof objects), objects, sizeof objects);
    memcpy(memory.span(memory.context, 0x9fb96a, sizeof backgrounds), backgrounds, sizeof backgrounds);
    memcpy(memory.span(memory.context, 0x9fcd2a, sizeof table), table, sizeof table);
}

static XtrImageFault claim(XtrFrontHeap *heap, bool low)
{
    const XtrProgramPool p = race_pools[low ? 0 : 1];
    const XtrFrontHeapStatus result = xtr_front_heap_claim(heap, low, p.base, p.size);
    if (result == XTR_FRONT_HEAP_OK) return (XtrImageFault){0};
    if (result == XTR_FRONT_HEAP_NO_MEMORY) return (XtrImageFault){.file = XTR_FILE_NO_MEMORY};
    return (XtrImageFault){.reason = low ? "XTR Race low pool overlaps live FrontEnd data" :
                                         "XTR canonical Race fast pool is not available"};
}

XtrImageFault xtr_race_image_open(XtrRaceImage *image, XtrFrontHeap *heap, const char *path)
{
    XtrRaceImage candidate = {0};
    const XtrFileStatus status = xtr_file_read_bounded(path, RACE_FILE_LIMIT, &candidate.file);
    if (status == XTR_FILE_ABSENT) return (XtrImageFault){0};
    if (status != XTR_FILE_OK)
        return (XtrImageFault){status == XTR_FILE_BAD_SIZE ? "Invalid Race program size" : NULL, status};
    XtrImageFault fault = {.reason = xtr_program_error(xtr_program_parse(&candidate.data, candidate.file.bytes,
                                                                       candidate.file.size))};
    if (!fault.reason) {
        if (candidate.data.entry != XTR_RACE_IMAGE_ENTRY || candidate.data.count != RACE_HUNKS)
            fault.reason = "Race program does not use the compiled layout";
        else
            fault.reason = xtr_program_error(xtr_program_check_pools(&candidate.data, race_pools,
                                                                    sizeof race_pools / sizeof *race_pools));
    }
    if (!fault.reason) fault = claim(heap, false); /* Fixed between launches. */
    if (fault.reason || fault.file != XTR_FILE_OK)
        xtr_race_image_close(&candidate);
    else
        *image = candidate;
    return fault;
}

XtrImageFault xtr_race_image_install(const XtrRaceImage *image, XtrFrontHeap *heap, XtrNativeStorage *storage)
{
    if (!image->file.bytes)
        return (XtrImageFault){.reason = "No compatible cold Race program staged beside FrontEnd.xtrp"};
    const XtrImageFault fault = claim(heap, true);
    if (fault.reason || fault.file != XTR_FILE_OK) return fault;
    return (XtrImageFault){.reason = install(storage, &image->data)};
}

void xtr_race_image_close(XtrRaceImage *image)
{
    xtr_asset_file_destroy(&image->file);
    *image = (XtrRaceImage){0};
}
