#include "chunky_frame.h"

#include <stdbool.h>

#define WIDTH XTR_CHUNKY_WIDTH
#define HEIGHT XTR_CHUNKY_HEIGHT

void xtr_chunky_read_lanes(uint8_t *dest, const uint8_t *source, size_t bytes)
{
    for (size_t start = 0; start < bytes; start += 16)
        for (unsigned i = 0; i < 8; ++i) {
            dest[start + i] = source[start + 2 * i];
            dest[start + 8 + i] = source[start + 2 * i + 1];
        }
}

static void stamp(XtrUiCanvas out, XtrChunkyBox view, const uint8_t *glyph, int x, int y, int w, int h,
                  const uint32_t *colours, unsigned count)
{
    /* Check the bounds once for a fully visible, native-size glyph. */
    if (out.scale == 1 && x >= view.left && y >= view.top &&
        x - view.left <= view.width - w && y - view.top <= view.height - h && count <= 16 &&
        out.format <= XTR_PIXEL_BGRA) {
        uint32_t encoded[16] = {0};
        for (unsigned pen = 1; pen < count; ++pen)
            encoded[pen] = xtr_encode_pixel(0xff000000u | colours[pen], out.format);
        const int pitch = out.pitch ? out.pitch : out.width;
        uint32_t *dst = out.pixels + y * pitch;
        for (int j = 0; j < h; ++j) {
            bool drawn = false;
            for (int i = 0; i < w; ++i) {
                const unsigned pen = *glyph++;
                if (pen && pen < count) {
                    dst[x + i] = encoded[pen];
                    drawn = true;
                }
            }
            if (drawn && out.retained_sky) out.retained_sky[y + j] = 0;
            dst += pitch;
        }
        return;
    }
    for (int j = 0; j < h; ++j) {
        for (int i = 0; i < w; ++i) {
            const unsigned index = glyph[j * w + i];
            if (index && index < count)
                xtr_ui_texel(out, view, x + i * out.scale, y + j * out.scale, 0xff000000u | colours[index]);
        }
    }
}

static void timer(XtrUiCanvas out, XtrChunkyBox view, const uint8_t *digits, int time, int y,
                  const uint32_t colours[4])
{
    int cells[8] = {11, 11, 10, 11, 11, 10, 11, 11};
    if (time >= 0) {
        const int cs = time % 100, ss = time / 100 % 60, mm = time / 6000 % 100;
        cells[0] = mm / 10;
        cells[1] = mm % 10;
        cells[3] = ss / 10;
        cells[4] = ss % 10;
        cells[6] = cs / 10;
        cells[7] = cs % 10;
    }
    for (int i = 0; i < 8; ++i)
        stamp(out, view, digits + cells[i] * 64, view.left + view.width + (i * 8 - 64) * out.scale, y, 8, 8, colours, 4);
}

void xtr_chunky_draw_canvas_hud(XtrUiCanvas out, const uint8_t art[XTR_HUD_ART_BYTES],
                                XtrHudValues hud, int lap_times, XtrChunkyBox view)
{
    if (view.left < 0 || view.top < 0 || view.width < 1 || view.height < 1 ||
        view.left > out.width - view.width || view.top > out.height - view.height) return;
    static const uint32_t text[4] = {0, 0, 0xffaa00, 0xf9f9f9};
    static const uint32_t best[4] = {0, 0, 0xffaa00, 0xffaa00};
    static const uint32_t lap[16] = {[6] = 0xffaa00, [11] = 0xffff00};
    const uint8_t *digits = art + XTR_HUD_LABEL_BYTES;
    const uint8_t *ranks = digits + XTR_HUD_DIGIT_BYTES;
    const uint8_t *laps = ranks + XTR_HUD_RANK_BYTES;
    const int bottom = view.top + view.height;
    const int scale = out.scale;
    if (lap_times >= 0) timer(out, view, digits, hud.elapsed, view.top + scale, text);
    if (lap_times > 0) timer(out, view, digits, hud.best, view.top + 10 * scale, best);
    if (hud.lap) {
        stamp(out, view, art, view.left + 8 * scale, bottom - 25 * scale, 16, 6, text, 4);
        if (hud.lap < 10)
            stamp(out, view, laps + hud.lap * 256, view.left + 8 * scale, bottom - 18 * scale, 16, 16, lap, 16);
    }
    if (hud.rank >= 1 && hud.rank <= 8)
        stamp(out, view, ranks + (hud.rank - 1) * 512, view.left + view.width - 32 * scale,
              bottom - 18 * scale, 32, 16, text, 4);
}

void xtr_chunky_draw_hud(uint32_t frame[XTR_CHUNKY_PIXELS], const uint8_t art[XTR_HUD_ART_BYTES],
                         XtrHudValues hud, int lap_times, XtrChunkyBox view)
{
    xtr_chunky_draw_canvas_hud((XtrUiCanvas){frame, WIDTH, HEIGHT, 1}, art, hud, lap_times, view);
}
