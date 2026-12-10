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

/* Copy whole groups of sixteen from Race's alternating byte lanes. */
void xtr_chunky_read_lanes(uint8_t *dest, const uint8_t *source, size_t bytes);
void xtr_chunky_draw_hud(uint32_t frame[XTR_CHUNKY_PIXELS], const uint8_t art[XTR_HUD_ART_BYTES],
                         XtrHudValues hud, int lap_times, XtrChunkyBox view);
void xtr_chunky_draw_canvas_hud(uint32_t *frame, int pitch, const uint8_t art[XTR_HUD_ART_BYTES],
                                XtrHudValues hud, int lap_times, XtrChunkyBox view);

#ifdef __cplusplus
}
#endif
#endif
