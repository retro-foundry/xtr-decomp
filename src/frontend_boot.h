#ifndef XTR_FRONTEND_BOOT_H
#define XTR_FRONTEND_BOOT_H

#include "asset_files.h"
#include "callback_state.h"
#include "frontend_startup.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    XtrMenuMemory memory;
    XtrAssetRoots roots;
    XtrBootRead read_setting;
    XtrBootEntropy entropy;
    bool (*allocate_display)(void *);
    void (*call)(void *, uint32_t);
} XtrFrontendBoot;

typedef struct {
    const char *reason;
    uint32_t address;
    XtrFileStatus file;
    const char *path;
} XtrBootFault;

XtrBootFault xtr_frontend_boot(XtrCallbackState *, const XtrFrontendBoot *);

#ifdef __cplusplus
}
#endif
#endif
