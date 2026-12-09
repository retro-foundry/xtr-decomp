#ifndef XTR_COURSE_SERVICE_H
#define XTR_COURSE_SERVICE_H

#include "callback_state.h"
#include "menu_frontend.h"
#include "track_chunks.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_EXEC_BASE = 0x86a000, XTR_RACING_LIBRARY = 0x86a066,
    XTR_COURSE_OPEN = XTR_RACING_LIBRARY - 0x1e, XTR_COURSE_CLOSE = XTR_RACING_LIBRARY - 0x24,
    XTR_COURSE_REGISTER = XTR_RACING_LIBRARY - 0x42, XTR_COURSE_PREFERENCES = XTR_RACING_LIBRARY - 0x48,
    XTR_COURSE_LOAD_TILES = XTR_RACING_LIBRARY - 0x54, XTR_COURSE_LOAD_SOUND = XTR_RACING_LIBRARY - 0x5a,
    XTR_COURSE_RELEASE_DATA = 0x9fbb36, XTR_COURSE_RELOCATE_TILES = 0x9fc7d6,
};

typedef enum { XTR_COURSE_FAST, XTR_COURSE_REVERSE_FAST, XTR_COURSE_SAMPLES } XtrCoursePool;
typedef enum { XTR_COURSE_MAIN_ASSET, XTR_COURSE_NAMED_ASSET } XtrCourseAssetSlot;

typedef struct {
    XtrMenuMemory memory;
    void *context;
    uint32_t (*allocate)(void *context, uint32_t bytes, XtrCoursePool pool);
    void (*release)(void *context, XtrCallbackState *frame, uint32_t address, uint32_t bytes);
    /* A named resource must not invalidate the open track or sound file. */
    bool (*read)(void *context, XtrCourseAssetSlot slot, const char *path, XtrTrackAsset *asset);
    /* Optional. Distinguishes fatal host errors from authored missing data. */
    bool (*faulted)(void *context);
} XtrCourseService;

typedef struct {
    const char *reason;
    uint32_t address;
} XtrCourseFault;

XtrCourseFault xtr_course_service_step(XtrCallbackState *frame, const XtrCourseService *service);
XtrCourseFault xtr_course_relocate_tiles(const XtrCourseService *service, uint32_t library, bool *loaded);

#ifdef __cplusplus
}
#endif
#endif
