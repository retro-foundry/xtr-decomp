#ifndef XTR_RACE_RENDER_LIVE_H
#define XTR_RACE_RENDER_LIVE_H

#include "callback_state.h"
#include "chunky_frame.h"
#include "race_backdrop.h"
#include "race_canvas.h"
#include "race_effects.h"
#include "race_projection.h"
#include "race_present.h"
#include "race_raster.h"
#include "race_scene.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_RENDER_SNAPSHOT = 0x91cfae, XTR_RENDER_VIEWPORTS = 0x90fd08 };

typedef struct {
    unsigned clears, panoramas, tall_panoramas, dense_panoramas, ground_rows;
    unsigned cars, effects, objects, sprites, mirrored_sprites;
} XtrRenderStats;

enum { XTR_RACE_POSE_CARS = 8, XTR_RACE_POSE_EXTRA = XTR_RACE_POSE_CARS, XTR_RACE_BLEND_ONE = 65536 };

typedef struct {
    uint32_t camera_x, camera_z, car_x, car_z;
    uint16_t yaw, bearing, height;
} XtrRaceMotionPose;

typedef struct {
    XtrRaceMotionPose pose[XTR_RACE_POSE_CARS + 1];
    uint32_t course, profile, extra_target;
    uint16_t cars, views, extra_yaw_mode;
    bool extra;
} XtrRaceMotion;

typedef struct {
    XtrProjectionRow *depths;
    XtrRoadLine *lines;
    unsigned capacity;
    uint16_t camera_height, horizon, source_rows, target_rows, road_rows, base_road_rows;
    XtrDrawDistance distance;
    bool tall;
    uint32_t direction_x, direction_z;
    uint16_t width, output_height, samples;
    bool half_step, have_lines;
} XtrSampledRoad;

/* Zero-initialize once. Scratch buffers are reserved on load/resize and
   shared by every view and all interpolated draws. */
typedef struct {
    XtrSceneEntry *scene;
    size_t scene_capacity;
    uint16_t ground_columns[3 * XTR_CHUNKY_WIDTH];
    uint8_t *wide_pixels;
    size_t wide_capacity;
    XtrSampledRoad road;
    XtrPanoramaCache panorama;
    uint16_t output_width, output_height;
    XtrDrawDistance distance;
    bool smooth;
    XtrRaceMotion previous, current;
    bool have_motion, indexed_stale;
    XtrRoadColourCache *road_colours;
    XtrRaceCanvas canvas;
    uint32_t canvas_profile;
    XtrRenderStats stats;
} XtrRaceRenderer;

void xtr_race_renderer_release(XtrRaceRenderer *renderer);
bool xtr_race_configure_canvas(XtrRaceRenderer *, unsigned columns, unsigned rows);
bool xtr_race_reserve_scene(XtrRaceRenderer *, XtrEffectMemory);
const char *xtr_render_snapshot(XtrCallbackState *frame, XtrEffectMemory memory);
const char *xtr_render_viewports(XtrRaceRenderer *renderer, XtrCallbackState *frame,
                                XtrEffectMemory memory, bool trace);
void xtr_render_sample_motion(XtrRaceRenderer *renderer, XtrEffectMemory memory);
const char *xtr_render_present(XtrRaceRenderer *renderer, XtrEffectMemory memory, unsigned fraction);
bool xtr_render_can_draw_rgb(const XtrRaceRenderer *renderer);
const char *xtr_render_present_rgb(XtrRaceRenderer *, XtrEffectMemory, XtrRaceRgb *, uint8_t *scratch);


#ifdef __cplusplus
}
#endif
#endif
