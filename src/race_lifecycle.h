#ifndef XTR_RACE_LIFECYCLE_H
#define XTR_RACE_LIFECYCLE_H

#include <stdbool.h>
#include <stdint.h>
#include "callback_state.h"
#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RACE_LEGACY_PLANES = 6, XTR_RACE_LEGACY_PLANE_BYTES = 0x640,
    XTR_RACE_LIFECYCLE_ENTER = 0x90fb24, XTR_RACE_LIFECYCLE_RETURN = 0x90fb6c,
    XTR_RACE_DISPLAY_OWNER = 0x8dce9a, XTR_RACE_DISPLAY_LIST_OR_FLAGS = 0x8dd23c,
};

typedef struct {
    void *context;
    bool (*prepare_course)(void *);
    void (*enter_display)(void *);
    uint32_t (*reserve_workspace)(void *, uint32_t bytes);
    void (*arm_display)(void *);
    void (*stop_sound)(void *);
    void (*release_workspace)(void *);
    void (*release_heap)(void *);
    void (*leave_display)(void *);
} XtrRaceLifecycle;

bool xtr_race_enter(const XtrRaceLifecycle *race);
void xtr_race_leave(const XtrRaceLifecycle *race);
void xtr_race_lifecycle_start(XtrCallbackState *, XtrMenuMemory, const XtrRaceLifecycle *);
void xtr_race_lifecycle_return(XtrCallbackState *, XtrMenuMemory, const XtrRaceLifecycle *);
uint16_t xtr_race_display_handoff(uint16_t ownership, bool resume);
void xtr_race_legacy_plane_addresses(uint32_t base, uint32_t addresses[XTR_RACE_LEGACY_PLANES]);
void xtr_race_display_enter(XtrCallbackState *, XtrMenuMemory);
void xtr_race_display_arm(XtrCallbackState *, XtrMenuMemory);
void xtr_race_display_leave(XtrCallbackState *, XtrMenuMemory);

#ifdef __cplusplus
}
#endif
#endif
