#include "chunky_frame.h"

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

static void stamp(uint32_t *frame, int pitch, XtrChunkyBox view, const uint8_t *glyph, int x, int y, int w, int h,
                  const uint32_t *colours, unsigned count)
{
    for (int j = 0; j < h; ++j) {
        if (y + j < view.top || y + j >= view.top + view.height) continue;
        for (int i = 0; i < w; ++i) {
            const unsigned index = glyph[j * w + i];
            if (index && index < count && x + i >= view.left && x + i < view.left + view.width)
                frame[(y + j) * pitch + x + i] = 0xff000000u | colours[index];
        }
    }
}

static void timer(uint32_t *frame, int pitch, XtrChunkyBox view, const uint8_t *digits, int time, int y,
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
        stamp(frame, pitch, view, digits + cells[i] * 64, view.left + view.width - 64 + i * 8, y, 8, 8, colours, 4);
}

void xtr_chunky_draw_canvas_hud(uint32_t *frame, int pitch, const uint8_t art[XTR_HUD_ART_BYTES],
                                XtrHudValues hud, int lap_times, XtrChunkyBox view)
{
    if (view.left < 0 || view.top < 0 || view.width < 1 || view.height < 1 ||
        view.left > pitch - view.width || view.top > HEIGHT - view.height) return;
    static const uint32_t text[4] = {0, 0, 0xffaa00, 0xf9f9f9};
    static const uint32_t best[4] = {0, 0, 0xffaa00, 0xffaa00};
    static const uint32_t lap[16] = {[6] = 0xffaa00, [11] = 0xffff00};
    const uint8_t *digits = art + XTR_HUD_LABEL_BYTES;
    const uint8_t *ranks = digits + XTR_HUD_DIGIT_BYTES;
    const uint8_t *laps = ranks + XTR_HUD_RANK_BYTES;
    const int bottom = view.top + view.height;
    if (lap_times >= 0) timer(frame, pitch, view, digits, hud.elapsed, view.top + 1, text);
    if (lap_times > 0) timer(frame, pitch, view, digits, hud.best, view.top + 10, best);
    if (hud.lap) {
        stamp(frame, pitch, view, art, view.left + 8, bottom - 25, 16, 6, text, 4);
        if (hud.lap < 10)
            stamp(frame, pitch, view, laps + hud.lap * 256, view.left + 8, bottom - 18, 16, 16, lap, 16);
    }
    if (hud.rank >= 1 && hud.rank <= 8)
        stamp(frame, pitch, view, ranks + (hud.rank - 1) * 512, view.left + view.width - 32,
              bottom - 18, 32, 16, text, 4);
}

void xtr_chunky_draw_hud(uint32_t frame[XTR_CHUNKY_PIXELS], const uint8_t art[XTR_HUD_ART_BYTES],
                         XtrHudValues hud, int lap_times, XtrChunkyBox view)
{
    xtr_chunky_draw_canvas_hud(frame, WIDTH, art, hud, lap_times, view);
}
