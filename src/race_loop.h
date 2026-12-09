#ifndef XTR_RACE_LOOP_H
#define XTR_RACE_LOOP_H

#include "callback_state.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RACE_RENDER_WAIT = 0x91cc2c,
    XTR_RACE_RENDER_RESUME = 0x91cc54,
    XTR_RACE_FRAME_PUBLISHED = 0x91cd90,
};

typedef enum {
    XTR_RACE_FIELD_PALETTE, XTR_RACE_FIELD_EFFECT_SLOT, XTR_RACE_FIELD_COURSE_OBJECTS,
    XTR_RACE_FIELD_TRANSIENTS, XTR_RACE_FIELD_RESULTS,
} XtrRaceFieldStage;

/* Game-specific calls made across the remaining C++ callback boundary.
 * Read/write and stack calls use the same checked storage as the callbacks. */
typedef struct {
    void *context;
    XtrCallbackState *frame;
    uint16_t (*read16)(void *, uint32_t);
    uint32_t (*read32)(void *, uint32_t);
    void (*write16)(void *, uint32_t, uint16_t);
    void (*write32)(void *, uint32_t, uint32_t);
    void (*push_continuation)(void *, uint32_t);
    uint32_t (*pop_continuation)(void *, bool packed);
    void (*phase)(void *, uint32_t entry, uint32_t continuation);
    void (*stage)(void *, XtrRaceFieldStage);
    void (*input)(void *, uint8_t controls, bool fire);
    bool (*returned_to_menu)(void *);
    void (*step)(void *);
} XtrRaceLoop;

typedef enum {
    XTR_RACE_LOOP_WAIT, XTR_RACE_LOOP_FRAME, XTR_RACE_LOOP_MENU,
    XTR_RACE_LOOP_BROKEN_RING, XTR_RACE_LOOP_NO_BOUNDARY,
} XtrRaceLoopResult;

void xtr_race_begin_render(const XtrRaceLoop *loop);
void xtr_race_resume_render(const XtrRaceLoop *loop);
bool xtr_race_finish_publication(const XtrRaceLoop *loop);
void xtr_race_update_field(const XtrRaceLoop *loop);
XtrRaceLoopResult xtr_race_advance(const XtrRaceLoop *loop, uint8_t controls, bool *awaiting_release);

#ifdef __cplusplus
}
#endif
#endif
