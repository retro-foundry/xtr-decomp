#ifndef XTR_RACE_BACKDROP_H
#define XTR_RACE_BACKDROP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t bottom;
    uint32_t clear_offset, clear_bytes;
} XtrBackdropBand;

typedef struct {
    uint32_t first_source, first_destination;
    uint32_t height, width;
    uint32_t source_row_step, source_column_step;
} XtrPanorama;

typedef struct {
    const uint8_t *source;
    uint8_t (*rows)[30][360];
    bool allocation_attempted;
} XtrPanoramaCache;

enum { XTR_SKY_INDEX = 32 };

XtrBackdropBand xtr_backdrop_band(uint16_t width, uint16_t height, uint16_t previous,
                                   uint16_t current, uint16_t horizon, bool panorama, bool tall_view);
XtrPanorama xtr_panorama_plan(uint16_t width, uint16_t bottom, uint16_t view_heading,
                              bool dense_columns, bool tall_view);
uint64_t xtr_panorama_source_size(XtrPanorama plot);
bool xtr_panorama_draw_linear(XtrPanorama plot, uint16_t width, uint16_t pitch, uint16_t height,
                              uint8_t *destination, const uint8_t *source);
bool xtr_panorama_draw_sampled(XtrPanorama plot, uint16_t width, uint16_t pitch, uint16_t height, uint16_t source_rows,
                               uint16_t road_rows, unsigned x_scale, uint8_t *destination, const uint8_t *source,
                               uint16_t *clear_rows);
bool xtr_panorama_draw_sampled_cached(XtrPanorama plot, uint16_t width, uint16_t pitch, uint16_t height,
                                     uint16_t source_rows, uint16_t road_rows, unsigned x_scale,
                                     uint8_t *destination, const uint8_t *source, uint16_t *clear_rows,
                                     XtrPanoramaCache *cache);

/* Blit the column-major panorama into the race's byte-lane indexed buffer.
 * Column steps are signed big-endian longwords in the original layout table. */
bool xtr_panorama_draw(XtrPanorama plot, uint8_t *destination, size_t destination_size,
                         const uint8_t *source, size_t source_size, const uint8_t *column_steps);

#ifdef __cplusplus
}
#endif

#endif
