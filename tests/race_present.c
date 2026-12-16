#include "race_present.h"
#include "frame_memory.h"
#include "race_pause.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "race_present.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)

enum { BANK = 0x300080, CAR = 0x8e16da, W = XTR_CHUNKY_WIDTH, H = XTR_CHUNKY_HEIGHT };
static uint8_t captured[XTR_CHUNKY_PIXELS];
static uint32_t frame[XTR_CHUNKY_PIXELS], palette[256];
static XtrRaceArt art;

static void put16(XtrNativeStorage *s, uint32_t at, uint16_t value)
{
    const uint8_t bytes[] = {(uint8_t)(value >> 8), (uint8_t)value};
    CHECK(xtr_storage_load(s, at, bytes, sizeof(bytes)));
}

static void put32(XtrNativeStorage *s, uint32_t at, uint32_t value)
{
    put16(s, at, (uint16_t)(value >> 16));
    put16(s, at + 2, (uint16_t)value);
}

static void fill(XtrNativeStorage *s, uint32_t at, size_t bytes, uint8_t value)
{
    uint8_t *p = xtr_storage_write_span(s, at, bytes);
    CHECK(p);
    memset(p, value, bytes);
}

static void draw(XtrNativeStorage *s, size_t bytes)
{
    CHECK(!xtr_race_present_draw(s, &art, captured, bytes, palette, frame).error);
}

static void single(XtrNativeStorage *s)
{
    size_t bytes = 0;
    put16(s, 0x8e141c, 1);
    put16(s, 0x8e1428, W);
    put16(s, 0x8e142a, 3);
    put32(s, 0x8e1440, 0x91b8b2);
    put32(s, 0x902344, BANK);
    put16(s, BANK - 4, 1);
    fill(s, BANK, W, 9); // Only the bottom two rows were published.
    uint8_t *source = xtr_storage_write_span(s, BANK + W, 2 * W);
    CHECK(source);
    for (unsigned i = 0; i < 2 * W; ++i) source[i] = (uint8_t)(64 + i % 16);
    CHECK(!xtr_race_present_capture(s, captured, &bytes).error);
    CHECK(bytes == 2 * W && captured[0] == 64 && captured[1] == 66 &&
          captured[8] == 65 && captured[W + 15] == 79);
    put16(s, 0x90ecc4, 0); // Lights visible. Left -2 clips exactly two columns.
    fill(s, 0x91b722, 1, 0x3f);
    art.lights[0] = 4;
    art.lights[2] = 3;
    art.light_palette[3] = 0x336699;
    art.light_palette[4] = 0xff00ff;
    put32(s, 0x900f2c, 0x310000);
    put32(s, 0x310000 + 5 * 4, 0x00112233);
    put32(s, 0x900f30, 0x311000);
    put32(s, 0x311000, 0x00665544);
    palette[64] = 0x0000ffff;
    draw(s, bytes);
    CHECK(frame[0] == 0xff112233u && frame[6 * W] == 0xff665544u);
    CHECK(frame[64 * W] == 0xff336699u && frame[(H - 2) * W] == 0xff00ffffu);
    CHECK(xtr_race_present_draw(s, &art, captured, 1, palette, frame).error);
    put16(s, BANK - 4, 3);
    CHECK(xtr_race_present_capture(s, captured, &bytes).error && bytes == 2 * W);
}

static void split(XtrNativeStorage *s)
{
    enum { row_width = 64, rows = 4, stride = row_width * rows, left = 96, top = 124 };
    size_t bytes = 0;
    put16(s, 0x8e141c, 1);
    put16(s, 0x8e1ecc, 1); // Extra camera uses a viewport but has no player overlay.
    put16(s, 0x8e1428, row_width);
    put16(s, 0x8e142a, rows);
    put16(s, 0x8e1432, 1);
    put32(s, 0x8e1514, stride);
    put16(s, BANK - 4, 0);
    put16(s, BANK - 8, 1);
    fill(s, BANK, stride, 44);
    fill(s, BANK + stride, stride, 55);
    CHECK(!xtr_race_present_capture(s, captured, &bytes).error && bytes == XTR_CHUNKY_PIXELS);
    CHECK(captured[(top + 2) * W + left] == 32 && captured[(top + 3) * W + left] == 44 &&
          captured[(top + rows + 2) * W + left] == 55 && captured[(top + rows + 2) * W + left - 1] == 32);
    put16(s, 0x90ecc4, 0xfffe);
    put16(s, CAR + 0x2c, 1);
    palette[2] = 0x00aabbcc;
    art.items[0] = 2;
    draw(s, bytes);
    CHECK(frame[top * W + left - 1] == 0xff000000u &&
          frame[(top + 1) * W + left + 8] == 0xffaabbccu &&
          frame[(top + rows + 1) * W + left + 8] != 0xffaabbccu);

    put16(s, CAR + 0x2c, 0xfffe);
    art.items[(XTR_ITEM_TYPES + 1) * XTR_ITEM_WIDTH * XTR_ITEM_HEIGHT] = 2;
    draw(s, bytes);
    CHECK(frame[(top + 1) * W + left + 8] == 0xffaabbccu);
    fill(s, 0x8e14b9, 1, 2);
    draw(s, bytes);
    CHECK(frame[(top + 1) * W + left + 8] != 0xffaabbccu);

    put16(s, XTR_PAUSE_RACE_TYPE, 0x8000);
    put16(s, CAR + 0xe0, 123);
    put16(s, 0x8e1422, 2);
    put16(s, 0x90fa20 + 32, 0xffff);
    put16(s, 0x90fa20 + 34, 2 * 16 + 2);
    fill(s, CAR + 0xd1, 1, 3);
    art.hud[XTR_HUD_LABEL_BYTES + 3 * 64] = 3;
    for (int mode = -1; mode <= 1; ++mode) {
        put16(s, XTR_PAUSE_LAP_TIMES, (uint16_t)mode);
        draw(s, bytes);
        const uint32_t total = frame[(top + 1) * W + left + 128 - 8];
        const uint32_t detail = frame[(top + 2) * W + left + 128 - 16];
        CHECK((total == 0xfff9f9f9u) == (mode >= 0));
        CHECK((detail == 0xfff9f9f9u) == (mode > 0));
    }
    put16(s, 0x8e151c, 1);
    put32(s, XTR_PAUSE_TEXT, 0x320000);
    fill(s, 0x320000, 1, 'A');
    fill(s, 0x8e59f0 + 'A' - 32, 1, 0x80);
    put16(s, XTR_PAUSE_ROW, 0);
    draw(s, bytes);
    CHECK(frame[104 * W + 96] == 0xfff0a200u);
    CHECK(frame[105 * W + 97] == 0xfff0fdf0u);

    put16(s, BANK - 8, 250);
    bytes = 123;
    captured[0] = 0xee;
    CHECK(xtr_race_present_capture(s, captured, &bytes).error && bytes == 123 && captured[0] == 0xee);
}

static void wide_countdown(XtrNativeStorage *s)
{
    enum { pitch = 912, left = (pitch - XTR_LIGHT_WIDTH) / 2, panel = H / 4 };
    static uint8_t pixels[pitch * H];
    static uint32_t wide[pitch * H];
    const uint32_t lamp = 0xff5aa5ccu;
    const XtrRaceCanvas single_view = {pixels, pitch, H, 1, pitch};
    const XtrRaceCanvas split_views = {pixels, pitch / 2, panel, 4, pitch};
    memset(art.lights, 0, sizeof art.lights);
    art.light_palette[1] = lamp & 0xffffffu;
    art.lights[0] = art.lights[12 * XTR_LIGHT_WIDTH] = art.lights[31 * XTR_LIGHT_WIDTH] = 1;
    put16(s, 0x90d8c2, 0);
    put16(s, 0x90ecc4, 3);
    put16(s, 0x8e151c, 0);
    put16(s, 0x8e1ecc, 0);
    put16(s, 0x8e141c, 1);
    put16(s, 0x8e1428, W);
    put16(s, 0x8e142a, H);
    fill(s, 0x91b722, 1, 0x40);
    CHECK(!xtr_race_present_draw_canvas(s, &art, single_view, palette, wide).error);
    CHECK(wide[8 * pitch + left] == lamp && wide[39 * pitch + left] == lamp);
    CHECK(wide[64 * pitch + (pitch - W) / 2] != lamp);

    put16(s, 0x8e141c, 4);
    put16(s, 0x8e1428, W / 2);
    put16(s, 0x8e142a, panel);
    CHECK(!xtr_race_present_draw_canvas(s, &art, split_views, palette, wide).error);
    for (unsigned i = 0; i < 4; ++i) CHECK(wide[(i * panel + 8) * pitch + left] == lamp);

    /* The slide begins above each panel. Draw the visible tail only,
       without touching the viewport above. */
    put16(s, 0x90ecc4, 4);
    fill(s, 0x91b722, 1, 0x36);
    CHECK(!xtr_race_present_draw_canvas(s, &art, split_views, palette, wide).error);
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(wide[i * panel * pitch + left] == lamp);
        CHECK(wide[((i + 1) * panel - 1) * pitch + left] != lamp);
    }
    put16(s, 0x90ecc4, 0xfffe);
    CHECK(!xtr_race_present_draw_canvas(s, &art, split_views, palette, wide).error);
    CHECK(wide[left] != lamp && wide[19 * pitch + left] != lamp);
}

static void high_resolution_ui(XtrNativeStorage *s)
{
    enum { pitch = 1067, rows = 600, scale = 2, left = (pitch - XTR_LIGHT_WIDTH * scale) / 2,
           indexed_pitch = 1088, rgb_pitch = 1072 };
    static uint8_t pixels[pitch * rows];
    static uint32_t frame[pitch * rows];
    const XtrRaceCanvas canvas = {pixels, pitch, rows, 1, pitch, rows, 320, 320};
    const uint32_t lamp = 0xff5aa5ccu;
    put16(s, 0x8e141c, 1);
    put16(s, 0x8e142a, H);
    put16(s, 0x90ecc4, 3);
    fill(s, 0x91b722, 1, 0x40);
    CHECK(!xtr_race_present_draw_canvas(s, &art, canvas, palette, frame).error);
    for (unsigned y = 16; y < 18; ++y)
        for (unsigned x = left; x < left + 2; ++x) CHECK(frame[y * pitch + x] == lamp);
    CHECK(frame[15 * pitch + left] != lamp && frame[18 * pitch + left] != lamp &&
          frame[16 * pitch + left - 1] != lamp && frame[16 * pitch + left + 2] != lamp);

    uint8_t *indexed = xtr_frame_alloc((size_t)indexed_pitch * rows);
    uint32_t *rgb = xtr_frame_alloc((size_t)rgb_pitch * rows * sizeof *rgb);
    CHECK(indexed && rgb && (uintptr_t)indexed % XTR_CACHE_LINE == 0 && (uintptr_t)rgb % XTR_CACHE_LINE == 0);
    CHECK(xtr_cache_pitch(pitch) == indexed_pitch && xtr_cache_pitch(pitch * sizeof *rgb) / sizeof *rgb == rgb_pitch);
    for (unsigned y = 0; y < rows; ++y) {
        memset(indexed + y * indexed_pitch, 0xee, indexed_pitch);
        for (unsigned x = 0; x < pitch; ++x) pixels[y * pitch + x] = (uint8_t)(x ^ y);
        memcpy(indexed + y * indexed_pitch, pixels + y * pitch, pitch);
    }
    memset(rgb, 0xa5, (size_t)rgb_pitch * rows * sizeof *rgb);
    const XtrRaceCanvas padded = {indexed, pitch, rows, 1, pitch, rows, 320, 320, indexed_pitch};
    CHECK(!xtr_race_present_draw_canvas(s, &art, canvas, palette, frame).error);
    CHECK(!xtr_race_present_draw_pitched(s, &art, padded, palette, rgb, rgb_pitch).error);
    for (unsigned y = 0; y < rows; ++y) {
        CHECK(!memcmp(rgb + y * rgb_pitch, frame + y * pitch, pitch * sizeof *rgb));
        CHECK(rgb[y * rgb_pitch + pitch] == 0xa5a5a5a5u);
    }
    /* The prefix represents sky even when its backing bytes contain old pixels. */
    XtrRaceCanvas sparse = padded;
    sparse.clear_sky_rows[0] = 24;
    for (unsigned y = 0; y < sparse.clear_sky_rows[0]; ++y) {
        memset(pixels + y * pitch, 32, pitch);
        memset(indexed + y * indexed_pitch, 0xee, indexed_pitch);
    }
    CHECK(!xtr_race_present_draw_canvas(s, &art, canvas, palette, frame).error);
    CHECK(!xtr_race_present_draw_pitched(s, &art, sparse, palette, rgb, rgb_pitch).error);
    for (unsigned y = 0; y < rows; ++y)
        CHECK(!memcmp(rgb + y * rgb_pitch, frame + y * pitch, pitch * sizeof *rgb));

    const XtrPixelFormat formats[] = {XTR_PIXEL_RGBA, XTR_PIXEL_BGRA};
    for (unsigned i = 0; i < sizeof formats / sizeof formats[0]; ++i) {
        CHECK(!xtr_race_present_draw_format(s, &art, sparse, palette, rgb, rgb_pitch, formats[i]).error);
        for (unsigned y = 0; y < rows; ++y) {
            for (unsigned x = 0; x < pitch; ++x) {
                const uint32_t argb = frame[y * pitch + x];
                const unsigned r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;
                const unsigned a = argb >> 24;
                const uint32_t converted = ((formats[i] == XTR_PIXEL_RGBA ? r : b) << 24) |
                    (g << 16) | ((formats[i] == XTR_PIXEL_RGBA ? b : r) << 8) | a;
                CHECK(rgb[y * rgb_pitch + x] == converted);
            }
            CHECK(rgb[y * rgb_pitch + pitch] == 0xa5a5a5a5u);
        }
    }
    xtr_frame_free(rgb);
    xtr_frame_free(indexed);
}

static void retained_sky(void)
{
    enum { WIDTH = 4, PITCH = 5, HEIGHT = 4 };
    uint32_t frame[PITCH * HEIGHT] = {0};
    uint32_t gradient[HEIGHT] = {0xff102030u, 0xff304050u, 0xff506070u, 0xff708090u};
    uint32_t retained[HEIGHT] = {0};
    uint8_t indexed[PITCH * HEIGHT] = {0};
    XtrRaceRgb rgb = {.pixels = frame, .gradient = gradient, .retained_sky = retained,
                     .width = WIDTH, .pitch = PITCH, .height = HEIGHT};
    rgb.colours[0] = 0xff506070u;
    xtr_race_present_rgb_sky(&rgb, indexed, PITCH, 3, 2);
    CHECK(retained[0] == gradient[0] && retained[1] == gradient[1] && !retained[2]);
    for (unsigned x = 0; x < WIDTH; ++x) CHECK(frame[x] == gradient[0] && frame[PITCH + x] == gradient[1]);

    const XtrUiCanvas ui = {.pixels = frame, .width = WIDTH, .height = HEIGHT,
                            .scale = 1, .pitch = PITCH, .retained_sky = retained};
    xtr_ui_texel(ui, (XtrChunkyBox){0, 0, WIDTH, HEIGHT}, 0, 0, 0xff885522u);
    CHECK(frame[0] == 0xff885522u && !retained[0] && retained[1] == gradient[1]);
    xtr_race_present_rgb_sky(&rgb, indexed, PITCH, 3, 2);
    CHECK(frame[0] == gradient[0] && retained[0] == gradient[0]);

    gradient[0] = 0xff385575u;
    xtr_race_present_rgb_sky(&rgb, indexed, PITCH, 3, 1);
    CHECK(frame[0] == gradient[0] && frame[PITCH] == rgb.colours[0]);
    CHECK(retained[0] == gradient[0] && !retained[1] && !retained[2] && frame[PITCH - 1] == 0);
}

int main(void)
{
    XtrNativeStorage storage;
    CHECK(xtr_storage_create(&storage));
    single(&storage);
    split(&storage);
    wide_countdown(&storage);
    high_resolution_ui(&storage);
    retained_sky();
    xtr_storage_destroy(&storage);
    puts("Solo and split rows, gradients, classic and wide lights, scores, items, and the pause overlay passed");
    return EXIT_SUCCESS;
}
