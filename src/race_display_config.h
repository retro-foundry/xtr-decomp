#ifndef XTR_RACE_DISPLAY_CONFIG_H
#define XTR_RACE_DISPLAY_CONFIG_H

#include "native_storage.h"
#include "race_effect_tick.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_DISPLAY_CHOOSE_PROFILE = 0x919f50, XTR_DISPLAY_CREATE_WORKSPACE = 0x91a1fa,
    XTR_DISPLAY_ALLOCATE_BANKS = 0x91a278, XTR_DISPLAY_CLEAR_BANKS = 0x91a592, XTR_DISPLAY_BIND_RASTER = 0x91a764,
    XTR_DISPLAY_BUILD_SCRATCH = 0x91a91a, XTR_DISPLAY_FILL_GRADIENT = 0x91aa58, XTR_DISPLAY_SWAP_BANKS = 0x91acda,
    XTR_DISPLAY_BUILD_PROJECTION = 0x918ba0,
};

typedef struct {
    XtrEffectMemory memory;
    const XtrNativeStorage *storage;
    uint32_t *palette;
    uint32_t (*allocate)(void *context, uint32_t bytes, bool fast);
} XtrDisplayConfig;

XtrEffectFault xtr_display_choose_profile(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_display_create_workspace(XtrCallbackState *frame, const XtrDisplayConfig *config);
void xtr_display_allocate_banks(XtrCallbackState *frame, const XtrDisplayConfig *config);
void xtr_display_swap_banks(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_display_clear_banks(XtrCallbackState *frame, XtrEffectMemory memory);
void xtr_display_reset_dirty_rows(XtrEffectMemory memory, uint16_t last_row);
XtrEffectFault xtr_display_bind_raster(XtrCallbackState *frame, const XtrDisplayConfig *config);
XtrEffectFault xtr_display_build_scratch(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_display_fill_gradient(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_display_build_projection(XtrCallbackState *frame, XtrEffectMemory memory);
XtrEffectFault xtr_display_prepare(XtrCallbackState *frame, const XtrDisplayConfig *config);
XtrEffectFault xtr_display_config_action(XtrCallbackState *frame, const XtrDisplayConfig *config, uint32_t entry);
XtrEffectFault xtr_display_refresh(XtrCallbackState *frame, const XtrDisplayConfig *config);

#ifdef __cplusplus
}
#endif
#endif
