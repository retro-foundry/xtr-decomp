#ifndef XTR_FRONT_ASSETS_H
#define XTR_FRONT_ASSETS_H

#include "asset_files.h"
#include "front_heap.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_FRONT_LIST_SOUNDS = 0x9fb25a, XTR_FRONT_LIST_TRACKS = 0x9fb1ba,
    XTR_FRONT_FILE_SIZE = XTR_RACING_LIBRARY - 0x30, XTR_FRONT_FILE_READ = XTR_RACING_LIBRARY - 0x36,
    XTR_FRONT_FILE_SIZE_DIRECT = 0x9fb98e, XTR_FRONT_FILE_READ_DIRECT = 0x9fb9e0,
    XTR_FRONT_ASSET_NAME = 96,
};

typedef struct {
    XtrAssetRoots roots;
    XtrMenuMemory memory;
    const XtrFrontHeap *heap;
    void *context;
    bool (*write)(void *context, uint32_t address, const uint8_t *bytes, size_t size);
} XtrFrontAssetHost;

typedef struct {
    const char *reason;
    uint32_t address;
    XtrFileStatus status;
    char name[XTR_FRONT_ASSET_NAME];
} XtrFrontAssetFault;

/* Read the original ASCII resource name without using the host locale. */
const char *xtr_front_asset_name(XtrMenuMemory memory, uint32_t address, bool allow_empty,
                                 char name[XTR_FRONT_ASSET_NAME]);
XtrFrontAssetFault xtr_front_asset_step(XtrCallbackState *frame, const XtrFrontAssetHost *host);

#ifdef __cplusplus
}
#endif
#endif
