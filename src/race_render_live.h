#ifndef XTR_RACE_RENDER_LIVE_H
#define XTR_RACE_RENDER_LIVE_H

#include "callback_state.h"
#include "race_canvas.h"
#include "race_effects.h"
#include "race_scene.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_RENDER_SNAPSHOT = 0x91cfae, XTR_RENDER_VIEWPORTS = 0x90fd08 };

typedef struct {
    unsigned clears, panoramas, tall_panoramas, dense_panoramas, ground_rows;
    unsigned cars, effects, objects, sprites, mirrored_sprites;
} XtrRenderStats;

/* Zero-initialize once. Buffers grow as needed and are reused by all views. */
typedef struct {
    XtrSceneEntry *scene;
    size_t scene_capacity;
    uint16_t *ground_columns;
    size_t ground_stride;
    uint8_t *wide_pixels;
    size_t wide_capacity;
    uint16_t output_width, output_height;
    bool extended_distance;
    XtrRaceCanvas canvas;
    XtrRenderStats stats;
} XtrRaceRenderer;

void xtr_race_renderer_release(XtrRaceRenderer *renderer);
const char *xtr_render_snapshot(XtrCallbackState *frame, XtrEffectMemory memory);
const char *xtr_render_viewports(XtrRaceRenderer *renderer, XtrCallbackState *frame,
                                XtrEffectMemory memory, bool trace);

#ifdef __cplusplus
}
#endif
#endif
