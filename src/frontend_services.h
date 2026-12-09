#ifndef XTR_FRONTEND_SERVICES_H
#define XTR_FRONTEND_SERVICES_H

#include "front_assets.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_FRONT_ENTROPY = 0x87bfb0,
    XTR_FRONT_OPEN_TAKEOVER = 0x9fb2d0, XTR_FRONT_OPEN_LIBRARY = 0x9fb956,
    XTR_FRONT_ALLOCATE = XTR_FRONT_EXEC_BASE - 0xc6, XTR_FRONT_FREE = XTR_FRONT_EXEC_BASE - 0xd2,
    XTR_FRONT_AVAILABLE = XTR_FRONT_EXEC_BASE - 0xd8, XTR_FRONT_RANDOM_WORDS = 624,
};

typedef struct {
    XtrMenuMemory data;
    uint32_t (*read32)(void *, uint32_t);
    bool (*write)(void *, uint32_t, const uint8_t *, size_t);
} XtrFrontServiceMemory;

typedef struct {
    XtrFrontServiceMemory memory;
    XtrAssetRoots roots;
    XtrFrontHeap heap;
    const uint16_t *entropy;
    size_t entropy_count, entropy_read;
    uint32_t random[XTR_FRONT_RANDOM_WORDS];
    unsigned random_index, calls;
} XtrFrontServices;

typedef struct {
    const char *reason;
    uint32_t address;
    XtrFileStatus file;
    char name[XTR_FRONT_ASSET_NAME];
} XtrFrontServiceFault;

/* The adapter owns the roots and any supplied entropy witness. */
bool xtr_front_services_open(XtrFrontServices *, XtrFrontServiceMemory, XtrAssetRoots,
                             const uint16_t *entropy, size_t count, uint32_t seed);
void xtr_front_services_close(XtrFrontServices *);
/* True for a handled service, even when that service reports a fault. */
bool xtr_front_service_call(XtrFrontServices *, XtrCallbackState *, XtrFrontServiceFault *);
XtrFrontServiceFault xtr_front_service_entropy(XtrFrontServices *, uint16_t *out);
XtrFrontServiceFault xtr_front_service_alloc_track(XtrFrontServices *, uint32_t size, XtrCoursePool, uint32_t *out);
XtrFrontServiceFault xtr_front_service_alloc_race(XtrFrontServices *, XtrCallbackState *, uint32_t size, uint32_t flags);
XtrFrontServiceFault xtr_front_service_release_race(XtrFrontServices *, XtrCallbackState *, uint32_t address, uint32_t size);
XtrFrontServiceFault xtr_front_service_release_track(XtrFrontServices *, XtrCallbackState *, uint32_t address, uint32_t size);
XtrFrontServiceFault xtr_front_service_heap_fault(XtrFrontHeapStatus, uint32_t address);

XtrFileStatus xtr_front_service_read_setting(const XtrFrontServices *, const char *name, uint8_t *, uint32_t size);
bool xtr_front_service_write_setting(const XtrFrontServices *, const char *name, const uint8_t *, uint32_t size);
bool xtr_front_service_save_lap_times(const XtrFrontServices *);

#ifdef __cplusplus
}
#endif
#endif
