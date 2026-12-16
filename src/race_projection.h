#ifndef XTR_RACE_PROJECTION_H
#define XTR_RACE_PROJECTION_H

#include <stdbool.h>
#include <stdint.h>
#include "race_canvas.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t tile_x, tile_z, center_x, center_z;
    uint32_t direction_x, direction_z;
} XtrRoadView;

typedef struct {
    uint32_t step_x, step_z;
    uint32_t local_x, local_z;
    uint16_t tile_slot;
    int32_t tile_x, tile_z;
    uint8_t extra_fraction;
} XtrRoadLine;

enum { XTR_PROJECTION_MAX_HORIZON = 256, XTR_PROJECTION_END = 0x753000 };

typedef struct {
    uint32_t distance, reciprocal;
} XtrProjectionRow;

typedef struct {
    uint16_t road_rows, sky_rows, last_row;
    uint32_t cutoff_offset;
} XtrHorizonProjection;

/* Write horizon - 1 paired rows. The caller publishes the end distance
 * separately, since the original leaves its reciprocal slot untouched. */
bool xtr_rebuild_road_projection(uint16_t camera_height, uint16_t horizon, bool tall,
                                 uint16_t width, uint16_t height, XtrProjectionRow *table,
                                 XtrHorizonProjection *projection);
XtrRoadView xtr_road_view(uint16_t x, uint16_t z, uint16_t basis_x, uint16_t basis_z);
bool xtr_road_has_line(uint32_t distance);
bool xtr_road_project_line(XtrRoadView view, uint32_t distance, uint32_t scale,
                           uint16_t width, bool half_step, XtrRoadLine *line);
XtrProjectionRow xtr_road_sample_depth(uint16_t camera_height, uint16_t horizon, bool tall,
                                       unsigned row, unsigned source_rows, unsigned target_rows);
XtrProjectionRow xtr_road_sample_depth_range(uint16_t camera_height, uint16_t horizon, bool tall,
                                             unsigned row, unsigned source_rows, unsigned target_rows, XtrDrawDistance);
unsigned xtr_road_sampled_rows(uint16_t camera_height, uint16_t horizon, bool tall, unsigned source_rows,
                               unsigned target_rows, XtrDrawDistance, bool original_cutoff);
bool xtr_road_project_sampled_line(XtrRoadView, XtrProjectionRow, unsigned width, bool half_step,
                                   unsigned samples, unsigned output_height, XtrRoadLine *);

#ifdef __cplusplus
}
#endif

#endif
