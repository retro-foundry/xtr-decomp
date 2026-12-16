#ifndef XTR_RACE_PRESENT_H
#define XTR_RACE_PRESENT_H

#include "chunky_frame.h"
#include "native_storage.h"
#include "race_canvas.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_LIGHT_FRAMES = 5, XTR_LIGHT_WIDTH = 64, XTR_LIGHT_HEIGHT = 32, XTR_LIGHT_COLOURS = 16,
    XTR_RACE_LIGHT_BYTES = XTR_LIGHT_FRAMES * XTR_LIGHT_WIDTH * XTR_LIGHT_HEIGHT,
    XTR_ITEM_TYPES = 20, XTR_ITEM_WIDTH = 16, XTR_ITEM_HEIGHT = 15,
    XTR_RACE_ITEM_ART_BYTES = 2 * XTR_ITEM_TYPES * XTR_ITEM_WIDTH * XTR_ITEM_HEIGHT,
};

typedef struct {
    uint8_t hud[XTR_HUD_ART_BYTES];
    uint8_t lights[XTR_RACE_LIGHT_BYTES];
    uint8_t items[XTR_RACE_ITEM_ART_BYTES];
    uint32_t light_palette[XTR_LIGHT_COLOURS];
} XtrRaceArt;

typedef struct { const char *error; uint32_t address; } XtrRacePresentResult;

typedef struct {
    uint32_t *pixels, *gradient;
    uint32_t *retained_sky; /* Optional opaque row colours. Zero marks an overwritten row. */
    uint32_t colours[256];
    unsigned width, pitch, height, solid_sky_rows;
} XtrRaceRgb;

void xtr_race_present_rgb_init(XtrRaceRgb *, const XtrNativeStorage *, XtrRaceCanvas,
                                const uint32_t palette[256], XtrPixelFormat);
void xtr_race_present_rgb_sky(XtrRaceRgb *, const uint8_t *indexed, unsigned pitch, unsigned sky_rows, unsigned clear_rows);
XtrRacePresentResult xtr_race_present_rgb_overlay(const XtrNativeStorage *, const XtrRaceArt *, XtrRaceCanvas,
                                                  const uint32_t palette[256], XtrRaceRgb *, XtrPixelFormat);


void xtr_race_present_light_palette(XtrRaceArt *art, const uint8_t rgb[XTR_LIGHT_COLOURS * 3]);
XtrRacePresentResult xtr_race_present_palette(const XtrNativeStorage *state, uint32_t palette[256]);
XtrRacePresentResult xtr_race_present_capture(const XtrNativeStorage *state,
                                              uint8_t pixels[XTR_CHUNKY_PIXELS], size_t *bytes);
XtrRacePresentResult xtr_race_present_draw(const XtrNativeStorage *state, const XtrRaceArt *art,
                                           const uint8_t *pixels, size_t bytes, const uint32_t palette[256],
                                           uint32_t frame[XTR_CHUNKY_PIXELS]);
XtrRacePresentResult xtr_race_present_draw_canvas(const XtrNativeStorage *state, const XtrRaceArt *art,
                                                 XtrRaceCanvas canvas, const uint32_t palette[256], uint32_t *frame);
XtrRacePresentResult xtr_race_present_draw_pitched(const XtrNativeStorage *, const XtrRaceArt *, XtrRaceCanvas,
                                                  const uint32_t palette[256], uint32_t *frame, unsigned pitch);
XtrRacePresentResult xtr_race_present_draw_format(const XtrNativeStorage *, const XtrRaceArt *, XtrRaceCanvas,
                                                 const uint32_t palette[256], uint32_t *frame, unsigned pitch,
                                                 XtrPixelFormat format);

#ifdef __cplusplus
}
#endif
#endif
