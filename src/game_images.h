#ifndef XTR_GAME_IMAGES_H
#define XTR_GAME_IMAGES_H

#include "asset_files.h"
#include "front_heap.h"
#include "native_storage.h"
#include "program_data.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_FRONT_IMAGE_ENTRY = 0x86c008, XTR_RACE_IMAGE_ENTRY = 0x8dce40,
    XTR_RACE_LOW_BASE = 0xf158, XTR_RACE_LOW_BYTES = 0x3000,
    XTR_RACE_FAST_BASE = 0x8dce38, XTR_RACE_FAST_BYTES = 0x47000,
};

typedef struct {
    XtrAssetFile file;
    XtrProgramData data;
} XtrRaceImage;

typedef struct {
    const char *reason;
    XtrFileStatus file;
} XtrImageFault;

XtrImageFault xtr_front_image_install(XtrNativeStorage *, const char *path);
void xtr_front_use_loader_data(XtrMenuMemory);
/* Open once into a zero-initialized image, after FrontEnd's allocations.
   The image owns its bytes until close. The Fast pool stays reserved for
   the lifetime of the heap. Missing Race is allowed until a race launch. */
XtrImageFault xtr_race_image_open(XtrRaceImage *, XtrFrontHeap *, const char *path);
XtrImageFault xtr_race_image_install(const XtrRaceImage *, XtrFrontHeap *, XtrNativeStorage *);
void xtr_race_image_close(XtrRaceImage *);

#ifdef __cplusplus
}
#endif
#endif
