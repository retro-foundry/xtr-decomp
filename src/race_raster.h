#ifndef XTR_RACE_RASTER_H
#define XTR_RACE_RASTER_H

#include "race_projection.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef const uint8_t *(*XtrRoadTexture)(void *context, int32_t tile);
typedef const uint8_t *(*XtrRoadGridTexture)(void *context, int32_t x, int32_t z);

typedef struct XtrRoadColourCache XtrRoadColourCache;
bool xtr_road_prepare_colours(XtrRoadColourCache **cache, const uint32_t palette[256]);
void xtr_road_reset_colours(XtrRoadColourCache *cache);
void xtr_road_free_colours(XtrRoadColourCache *cache);

/* Resolve the spacing between the two pixels of each original store pair. */
unsigned xtr_road_pair_gap(uint32_t original_walker);
bool xtr_road_column_order(uint16_t width, unsigned gap, const uint8_t *pair_steps, uint16_t *order);

/* Sample a scanline across the 128-tile row stride. Each texture is a
 * 64 by 64 grid stored in four-byte entries with the index in byte zero. */
bool xtr_road_draw_line(XtrRoadLine line, uint16_t width, const uint16_t *order,
                        uint8_t *output, XtrRoadTexture texture, void *context);
bool xtr_road_draw_linear(XtrRoadLine line, uint16_t width, uint8_t *output,
                          XtrRoadGridTexture texture, void *context);
bool xtr_road_draw_rgb(XtrRoadLine line, uint16_t width, uint32_t *output, XtrRoadGridTexture texture,
                       void *context, XtrRoadColourCache *cache, const uint32_t palette[256]);

#ifdef __cplusplus
}
#endif

#endif
