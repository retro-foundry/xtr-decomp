#ifndef XTR_FRONT_MUSIC_H
#define XTR_FRONT_MUSIC_H

#include "asset_files.h"
#include "front_heap.h"
#include "native_storage.h"
#include "startup_catalog.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_FRONT_MUSIC_LOAD = 0x86ce24, XTR_FRONT_MUSIC_RELEASE = 0x86cf4e,
    XTR_MODULE_POINTER = 0x8767fc, XTR_MODULE_LENGTH = 0x876800,
    XTR_MODULE_PATH_BYTES = sizeof("Modules/") + XTR_MODULE_NAME_BYTES,
};

typedef struct {
    XtrAssetRoots roots;
    XtrNativeStorage *storage;
    XtrFrontHeap *heap;
    unsigned *allocation_calls;
    void *context;
    void (*call)(void *context, uint32_t entry);
} XtrFrontMusicHost;

typedef struct {
    const char *reason;
    uint32_t address;
    XtrFrontHeapStatus heap;
    XtrFileStatus file;
    char path[XTR_MODULE_PATH_BYTES];
} XtrFrontMusicFault;

XtrFrontMusicFault xtr_front_music_load(XtrCallbackState *, const XtrFrontMusicHost *);
XtrFrontMusicFault xtr_front_music_release(XtrCallbackState *, const XtrFrontMusicHost *);

#ifdef __cplusplus
}
#endif
#endif
