#include "course_assets.h"

#include <stdio.h>

enum { ALLOCATION_ENTRY = 0x9fbe10 };

typedef struct {
    XtrFrontServices *services;
    XtrFrontServiceFault fault;
    XtrAssetFile files[2];
} Assets;

static bool failed(const XtrFrontServiceFault *f) { return f->reason || f->file != XTR_FILE_OK; }

static uint32_t allocate(void *context, uint32_t bytes, XtrCoursePool pool)
{
    Assets *a = context;
    if (failed(&a->fault)) return 0;
    uint32_t address;
    a->fault = xtr_front_service_alloc_track(a->services, bytes, pool, &address);
    return failed(&a->fault) ? 0 : address;
}

static void release(void *context, XtrCallbackState *frame, uint32_t address, uint32_t bytes)
{
    Assets *a = context;
    const XtrFrontServiceFault freed = xtr_front_service_release_track(a->services, frame, address, bytes);
    if (!failed(&a->fault)) a->fault = freed;
}

static bool read_asset(void *context, XtrCourseAssetSlot slot, const char *path, XtrTrackAsset *asset)
{
    Assets *a = context;
    *asset = (XtrTrackAsset){0};
    if (failed(&a->fault)) return false;
    if ((unsigned)slot >= sizeof a->files / sizeof *a->files) {
        a->fault = (XtrFrontServiceFault){.reason = "invalid XTR course asset slot", .address = ALLOCATION_ENTRY};
        return false;
    }
    XtrAssetFile *file = &a->files[slot];
    xtr_asset_file_destroy(file);
    const XtrFileStatus status = xtr_asset_file_read(&a->services->roots, path, XTR_FILE_ASSET, file);
    if (status == XTR_FILE_ABSENT) return false;
    if (status != XTR_FILE_OK) {
        a->fault = (XtrFrontServiceFault){.address = ALLOCATION_ENTRY, .file = status};
        snprintf(a->fault.name, sizeof a->fault.name, "%s", path);
        return false;
    }
    *asset = (XtrTrackAsset){file->bytes, file->size};
    return true;
}

static bool faulted(void *context) { return failed(&((Assets *)context)->fault); }

static XtrCourseService bind(XtrLiveCourse course, Assets *a)
{
    return (XtrCourseService){course.memory, a, allocate, release, read_asset, faulted};
}

static XtrFrontServiceFault finish(Assets *a, XtrCourseFault fault)
{
    for (size_t i = 0; i < sizeof a->files / sizeof *a->files; ++i)
        xtr_asset_file_destroy(&a->files[i]);
    return failed(&a->fault) ? a->fault : (XtrFrontServiceFault){.reason = fault.reason, .address = fault.address};
}

XtrFrontServiceFault xtr_course_assets_step(XtrLiveCourse course, XtrCallbackState *frame)
{
    Assets a = {.services = course.services};
    const XtrCourseService service = bind(course, &a);
    return finish(&a, xtr_course_service_step(frame, &service));
}

XtrFrontServiceFault xtr_course_assets_relocate(XtrLiveCourse course, uint32_t library, bool *loaded)
{
    Assets a = {.services = course.services};
    const XtrCourseService service = bind(course, &a);
    return finish(&a, xtr_course_relocate_tiles(&service, library, loaded));
}
