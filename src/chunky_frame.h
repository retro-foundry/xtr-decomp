#ifndef XTR_CHUNKY_FRAME_H
#define XTR_CHUNKY_FRAME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_CHUNKY_WIDTH = 320, XTR_CHUNKY_HEIGHT = 256,
    XTR_CHUNKY_PIXELS = XTR_CHUNKY_WIDTH * XTR_CHUNKY_HEIGHT,
    XTR_HUD_LABEL_BYTES = 16 * 6, XTR_HUD_DIGIT_BYTES = 12 * 8 * 8,
    XTR_HUD_RANK_BYTES = 8 * 32 * 16,
    XTR_HUD_ART_BYTES = XTR_HUD_LABEL_BYTES + XTR_HUD_DIGIT_BYTES + XTR_HUD_RANK_BYTES + 10 * 16 * 16,
};

typedef struct { int elapsed, best; unsigned rank, lap; } XtrHudValues;
typedef struct { int left, top, width, height; } XtrChunkyBox;
typedef enum { XTR_PIXEL_ARGB, XTR_PIXEL_RGBA, XTR_PIXEL_BGRA } XtrPixelFormat;
typedef struct {
    uint32_t *pixels;
    int width, height, scale, pitch;
    XtrPixelFormat format;
    uint32_t *retained_sky;
} XtrUiCanvas;

static inline uint32_t xtr_encode_pixel(uint32_t argb, XtrPixelFormat format)
{
    if (format == XTR_PIXEL_RGBA) return argb << 8 | argb >> 24;
    if (format == XTR_PIXEL_BGRA)
        return argb << 24 | ((argb << 8) & 0x00ff0000u) | ((argb >> 8) & 0x0000ff00u) | argb >> 24;
    return argb;
}

/* One art texel is always a square, integer power-of-two block. */
static inline void xtr_ui_texel(XtrUiCanvas out, XtrChunkyBox box, int x, int y, uint32_t colour)
{
    const int left = x < box.left ? box.left : x;
    const int top = y < box.top ? box.top : y;
    const int right = x + out.scale < box.left + box.width ? x + out.scale : box.left + box.width;
    const int bottom = y + out.scale < box.top + box.height ? y + out.scale : box.top + box.height;
    const int pitch = out.pitch ? out.pitch : out.width;
    colour = xtr_encode_pixel(colour, out.format);
    for (int j = top; j < bottom; ++j) {
        if (out.retained_sky) out.retained_sky[j] = 0;
        for (int i = left; i < right; ++i) out.pixels[j * pitch + i] = colour;
    }
}

/* Copy whole groups of sixteen from Race's alternating byte lanes. */
void xtr_chunky_read_lanes(uint8_t *dest, const uint8_t *source, size_t bytes);
void xtr_chunky_draw_hud(uint32_t frame[XTR_CHUNKY_PIXELS], const uint8_t art[XTR_HUD_ART_BYTES],
                         XtrHudValues hud, int lap_times, XtrChunkyBox view);
void xtr_chunky_draw_canvas_hud(XtrUiCanvas, const uint8_t art[XTR_HUD_ART_BYTES],
                                XtrHudValues hud, int lap_times, XtrChunkyBox view);

#ifdef __cplusplus
}
#endif
#endif
