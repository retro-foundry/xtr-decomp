#ifndef XTR_RACE_PROJECTION_H
#define XTR_RACE_PROJECTION_H

#include <stdbool.h>
#include <stdint.h>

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
    uint32_t column, tile_slot, pixel_counter;
} XtrRoadLine;

XtrRoadView xtr_road_view(uint16_t x, uint16_t z, uint16_t basis_x, uint16_t basis_z);
bool xtr_road_has_line(uint32_t distance);
bool xtr_road_project_line(XtrRoadView view, uint32_t distance, uint32_t scale,
                           uint16_t width, bool half_step, XtrRoadLine *line);

#ifdef __cplusplus
}
#endif

#endif
