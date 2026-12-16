#include "race_present.h"
#include "frame_memory.h"
#include "race_extra_view.h"
#include "race_pause.h"
#include "race_view_pose.h"

#include <string.h>

enum {
    WIDTH = XTR_CHUNKY_WIDTH, HEIGHT = XTR_CHUNKY_HEIGHT, PALETTE_SKY = 32,
    LOCAL_CAMERAS = 0x8e141c, EXTRA_CAMERA = 0x8e1ecc, VIEW_WIDTH = 0x8e1428, VIEW_HEIGHT = 0x8e142a,
    RASTER_PROFILE = 0x8e1440, TALL_VIEW = 0x8e1432, DRAW_BANK = 0x902344, VIEW_STRIDE = 0x8e1514,
    PUBLISHED_FIELD = 0x91cd90, TRACK_DESCRIPTOR = 0x8e1fa2,
    SKY_RAMP = 0x900f2c, GROUND_RAMP = 0x900f30, HORIZON_EXTENT = 0x8e14da,
    START_PHASE = 0x90ecc4, LIGHT_FRAME = 0x90d8c2, LIGHT_POSITION = 0x91b722, PAUSED = 0x8e151c,
    CAR_BASE = 0x8e16da, CAR_STRIDE = 0xe2,
};

typedef struct {
    unsigned count, columns, rows, panel_width, panel_height, left, top;
} SplitView;

static int min_int(int a, int b) { return a < b ? a : b; }
static int max_int(int a, int b) { return a > b ? a : b; }
static int clamp(int x, int from, int to) { return max_int(from, min_int(to, x)); }

static int gradient_distance(int pixels, int output_height)
{
    return pixels < 0 ? -((-pixels * HEIGHT + output_height - 1) / output_height) :
                        pixels * HEIGHT / output_height;
}

static int sampled_gradient(int y, int horizon, int base_horizon, int output_height)
{
    /* Keep the existing ramp on the scenery already in view. New floor
       rows between the two cutoffs use the far end of the ground ramp. */
    const int distance = y - base_horizon;
    return gradient_distance(y >= horizon ? max_int(0, distance) : distance, output_height);
}

static unsigned view_count(const XtrNativeStorage *state)
{
    return xtr_storage_peek16(state, LOCAL_CAMERAS) + (unsigned)(xtr_storage_peek16(state, EXTRA_CAMERA) != 0);
}

static bool split_view(const XtrNativeStorage *state, unsigned count, SplitView *view)
{
    const unsigned columns = xtr_storage_peek16(state, VIEW_WIDTH), rows = xtr_storage_peek16(state, VIEW_HEIGHT);
    if (count < 2 || count > 4 || columns < 64 || columns > WIDTH || (columns & 15) || !rows || rows > HEIGHT)
        return false;
    const unsigned panel_width = columns * (columns <= WIDTH / 2 ? 2u : 1u);
    const unsigned panel_height = xtr_race_panel_rows(rows, count, xtr_storage_peek16(state, TALL_VIEW));
    *view = (SplitView){count, columns, rows, panel_width, panel_height,
                        (WIDTH - panel_width) / 2, (HEIGHT - panel_height * count) / 2};
    return true;
}

void xtr_race_present_light_palette(XtrRaceArt *art, const uint8_t rgb[XTR_LIGHT_COLOURS * 3])
{
    for (unsigned i = 0; i < XTR_LIGHT_COLOURS; ++i)
        art->light_palette[i] = (uint32_t)rgb[i * 3] << 16 | (uint32_t)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
}

XtrRacePresentResult xtr_race_present_palette(const XtrNativeStorage *state, uint32_t palette[256])
{
    const uint32_t descriptor = xtr_storage_peek32(state, TRACK_DESCRIPTOR);
    const uint32_t colours = xtr_storage_peek32(state, descriptor + 120);
    if (!descriptor || !colours)
        return (XtrRacePresentResult){"XTR race display has no track palette", descriptor};
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = xtr_storage_peek32(state, colours + i * 4) & 0xffffffu;
    return (XtrRacePresentResult){0};
}

static XtrRacePresentResult capture_split(const XtrNativeStorage *state, unsigned count, uint8_t *pixels)
{
    SplitView view;
    if (!split_view(state, count, &view))
        return (XtrRacePresentResult){"invalid XTR viewport layout", PUBLISHED_FIELD};
    const uint32_t first = xtr_storage_peek32(state, DRAW_BANK), stride = xtr_storage_peek32(state, VIEW_STRIDE);
    if (first < XTR_LOW_END + 16u || first >= XTR_RACE_END ||
        stride != view.columns * view.rows || stride * view.count > XTR_RACE_END - first)
        return (XtrRacePresentResult){"invalid XTR viewport buffer chain", first};
    const uint8_t *source[4];
    unsigned dirty[4];
    for (unsigned i = 0; i < view.count; ++i) {
        const uint32_t address = first + stride * i;
        source[i] = xtr_storage_read_span(state, address, stride);
        dirty[i] = xtr_storage_peek16(state, first - 4u * (i + 1u)) + 1u;
        if (!source[i] || dirty[i] > view.rows)
            return (XtrRacePresentResult){"invalid XTR viewport extent", address};
    }
    memset(pixels, PALETTE_SKY, XTR_CHUNKY_PIXELS);
    for (unsigned i = 0; i < view.count; ++i) {
        const XtrIndexedViewport geometry = {
            (uint16_t)view.columns, (uint16_t)view.rows, (uint16_t)dirty[i],
            (uint16_t)view.panel_width, (uint16_t)view.panel_height, WIDTH,
        };
        uint8_t *target = pixels + (view.top + i * view.panel_height) * WIDTH + view.left;
        if (!xtr_copy_indexed_viewport(geometry, target, source[i]))
            return (XtrRacePresentResult){"invalid XTR viewport copy", first + stride * i};
    }
    return (XtrRacePresentResult){0};
}

XtrRacePresentResult xtr_race_present_capture(const XtrNativeStorage *state,
                                              uint8_t pixels[XTR_CHUNKY_PIXELS], size_t *bytes)
{
    const unsigned count = view_count(state);
    if (count > 1) {
        const XtrRacePresentResult result = capture_split(state, count, pixels);
        if (!result.error) *bytes = XTR_CHUNKY_PIXELS;
        return result;
    }
    if (xtr_storage_peek16(state, LOCAL_CAMERAS) != 1 || xtr_storage_peek16(state, EXTRA_CAMERA) ||
        xtr_storage_peek16(state, VIEW_WIDTH) != WIDTH || xtr_storage_peek32(state, RASTER_PROFILE) != 0x91b8b2)
        return (XtrRacePresentResult){"unsupported XTR screen mode", PUBLISHED_FIELD};
    const uint32_t bank = xtr_storage_peek32(state, DRAW_BANK);
    if (bank < XTR_LOW_END + 4u || bank >= XTR_RACE_END)
        return (XtrRacePresentResult){"XTR view buffer is outside race RAM", bank};
    const unsigned rows = xtr_storage_peek16(state, bank - 4) + 1u;
    const unsigned height = xtr_storage_peek16(state, VIEW_HEIGHT);
    if (rows > HEIGHT || height < rows)
        return (XtrRacePresentResult){"unexpected XTR race dimensions", bank};
    const uint32_t start = bank + (height - rows) * WIDTH;
    const uint32_t size = WIDTH * rows;
    const uint8_t *source = xtr_storage_read_span(state, start, size);
    if (start > XTR_RACE_END - size || !source)
        return (XtrRacePresentResult){"XTR chunky frame is outside race RAM", start};
    xtr_chunky_read_lanes(pixels, source, size);
    *bytes = size;
    return (XtrRacePresentResult){0};
}

static void draw_light(XtrUiCanvas out, const XtrRaceArt *art, XtrChunkyBox view,
                       unsigned light, int left, int top)
{
    const uint8_t *pixels = art->lights + light * XTR_LIGHT_WIDTH * XTR_LIGHT_HEIGHT;
    for (int y = 0; y < XTR_LIGHT_HEIGHT; ++y)
        for (int x = 0; x < XTR_LIGHT_WIDTH; ++x) {
            const unsigned colour = pixels[y * XTR_LIGHT_WIDTH + x];
            if (colour && colour < XTR_LIGHT_COLOURS)
                xtr_ui_texel(out, view, left + x * out.scale, top + y * out.scale,
                             0xff000000u | art->light_palette[colour]);
        }
}

static void draw_start_light(XtrUiCanvas out, const XtrRaceArt *art, XtrChunkyBox view,
                             unsigned light, int slide, bool wide, bool split)
{
    const int centre = view.left + (view.width - XTR_LIGHT_WIDTH * out.scale) / 2;
    if (wide) {
        /* Keep the original slide phase, but bring the lights down from
           the top of this viewport rather than across the track. */
        draw_light(out, art, view, light, centre, view.top + (8 + min_int(0, slide)) * out.scale);
    } else {
        draw_light(out, art, view, light, split ? centre : slide, split ? view.top + view.height / 4 : 64);
    }
}

static void score_digit(XtrUiCanvas out, const uint8_t *digits, XtrChunkyBox view,
                        unsigned glyph, int x, int y, bool alternate)
{
    const uint8_t *pixels = digits + glyph * 64u;
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 8; ++i) {
            const uint8_t c = pixels[j * 8 + i];
            if (c >= 2) xtr_ui_texel(out, view, x + i * out.scale, y + j * out.scale,
                                    alternate || c == 2 ? 0xffffaa00u : 0xfff9f9f9u);
        }
}

static void draw_scores(XtrUiCanvas out, const XtrNativeStorage *state, const XtrRaceArt *art,
                        uint32_t car, XtrChunkyBox view, int mode)
{
    if (mode < 0) return;
    const uint8_t *digits = art->hud + XTR_HUD_LABEL_BYTES;
    const int right = view.left + view.width, top = view.top, scale = out.scale;
    const int total = (int16_t)xtr_storage_peek16(state, car + 0xe0);
    const unsigned magnitude = (unsigned)(total < 0 ? -total : total);
    if (total < 0) score_digit(out, digits, view, 11, right - 32 * scale, top + scale, true);
    score_digit(out, digits, view, magnitude / 100 % 10, right - 24 * scale, top + scale, total < 0);
    score_digit(out, digits, view, magnitude / 10 % 10, right - 16 * scale, top + scale, total < 0);
    score_digit(out, digits, view, magnitude % 10, right - 8 * scale, top + scale, total < 0);
    const unsigned count = xtr_storage_peek16(state, 0x8e1422);
    if (!mode || !count || count > 8) return;
    const unsigned seat = xtr_storage_peek16(state, car + 0x32);
    const uint32_t layout = 0x90fa20u + (count - 1u) * 32u;
    for (unsigned i = 0; i < count; ++i) {
        const int cell = (int16_t)xtr_storage_peek16(state, layout + 2 * i);
        if (cell < 0) continue;
        const bool alternate = xtr_storage_peek16(state, layout + 16 + 2 * i) != 0;
        const unsigned score = xtr_storage_peek8(state, car + 0xd0 + i);
        const int x = right - (4 - (cell & 15)) * 8 * scale;
        const int y = top + cell / 16 * scale;
        const bool empty = i == seat || (score & 0x80u);
        score_digit(out, digits, view, empty ? 11 : score % 10, x, y, alternate);
        score_digit(out, digits, view, empty ? 11 : score / 10, x - 8 * scale, y, alternate);
    }
}

static void draw_item(XtrUiCanvas out, const uint32_t *palette, const XtrNativeStorage *state,
                      const XtrRaceArt *art, uint32_t player, XtrChunkyBox view)
{
    const int item = (int16_t)xtr_storage_peek16(state, player + 0x2c);
    if (!item || item < -XTR_ITEM_TYPES || item > XTR_ITEM_TYPES) return;
    if (item < 0 && ((xtr_storage_peek8(state, 0x8e14b9) & 2u) ||
                    (item == -5 && xtr_storage_peek16(state, player + 0x20) == 21))) return;
    const int index = item < 0 ? XTR_ITEM_TYPES - item - 1 : item - 1;
    const uint8_t *icon = art->items + index * XTR_ITEM_WIDTH * XTR_ITEM_HEIGHT;
    for (int y = 0; y < XTR_ITEM_HEIGHT; ++y)
        for (int x = 0; x < XTR_ITEM_WIDTH; ++x) {
            const unsigned colour = icon[y * XTR_ITEM_WIDTH + x];
            if (colour) xtr_ui_texel(out, view, view.left + (8 + x) * out.scale, view.top + (1 + y) * out.scale,
                                     0xff000000u | palette[colour]);
        }
}

static uint8_t pause_text_byte(const void *context, uint32_t address)
{
    return xtr_storage_peek8(context, address);
}

static void draw_options(XtrUiCanvas out, const XtrNativeStorage *state)
{
    const int scale = out.scale, top = out.height / 2 - 24 * scale;
    const int left = (out.width - 128 * scale) / 2;
    const XtrChunkyBox clip = {0, 0, out.width, out.height};
    const uint32_t dark = 0xff0f0000u, light = 0xfff0fdf0u, selected = 0xfff0a200u;
    for (int y = 0; y <= 48; ++y)
        for (int x = 0; x < 128; ++x) {
            if ((y == 0 && x == 127) || (y == 48 && x == 0)) continue;
            const bool border = y && x && (y >= 47 || y <= 2 || x <= 2 || x >= 126);
            xtr_ui_texel(out, clip, left + x * scale, top + y * scale, border ? light : dark);
        }
    const int selection = xtr_storage_peek16(state, XTR_PAUSE_ROW);
    uint8_t cells[XTR_PAUSE_ROWS][XTR_PAUSE_COLUMNS];
    xtr_pause_display_cells((XtrPauseDisplay){
        xtr_storage_peek32(state, XTR_PAUSE_TEXT), xtr_storage_peek16(state, XTR_PAUSE_PAGE),
        xtr_storage_peek16(state, 0x8e14a8), xtr_storage_peek16(state, 0x8e14b4),
        xtr_storage_peek16(state, 0x8e143a), xtr_storage_peek16(state, 0x8dfa70),
        xtr_storage_peek16(state, XTR_PAUSE_LAP_TIMES), xtr_storage_peek16(state, XTR_PAUSE_RACE_TYPE),
        xtr_storage_peek16(state, XTR_EXTRA_VIEW_CONFIG), xtr_storage_peek16(state, XTR_EXTRA_VIEW_CONFIG + 6),
    }, pause_text_byte, state, cells);
    for (int row = 0; row < XTR_PAUSE_ROWS; ++row)
        for (int column = 0; column < XTR_PAUSE_COLUMNS; ++column) {
            const int ch = cells[row][column];
            if (!ch) return;
            if (ch < 32 || ch >= 106) continue;
            for (int y = 0; y < 6; ++y) {
                const uint8_t glyph = xtr_storage_peek8(state, (uint32_t)(0x8e59f0 + y * 74 + ch - 32));
                for (int x = 0; x < 4; ++x)
                    if (glyph & (0x80 >> x))
                        xtr_ui_texel(out, clip, left + (column * 4 + x) * scale,
                                     top + (row * 6 + y) * scale, row == selection ? selected : light);
            }
        }
}

static void fill(uint32_t *dest, size_t count, uint32_t colour)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    size_t groups = count >> 3;
    if (groups) {
        __asm__ volatile (
            "1:\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "move.l %[colour],(%[dest])+\n\t"
            "subq.l #1,%[groups]\n\t"
            "bne.s 1b"
            : [dest] "+&a" (dest), [groups] "+&d" (groups)
            : [colour] "d" (colour)
            : "cc", "memory");
    }
    count &= 7u;
#endif
    for (size_t x = 0; x < count; ++x) dest[x] = colour;
}

static void expand_row(uint32_t *restrict dest, const uint8_t *restrict pixel,
                        const uint32_t *restrict colours, unsigned count)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    unsigned groups = count >> 2;
    if (groups) {
        uint32_t index;
        __asm__ volatile (
            "moveq #0,%[index]\n"
            "1:\n\t"
            "move.b (%[source])+,%[index]\n\t"
            "move.l (%[palette],%[index].w*4),(%[dest])+\n\t"
            "move.b (%[source])+,%[index]\n\t"
            "move.l (%[palette],%[index].w*4),(%[dest])+\n\t"
            "move.b (%[source])+,%[index]\n\t"
            "move.l (%[palette],%[index].w*4),(%[dest])+\n\t"
            "move.b (%[source])+,%[index]\n\t"
            "move.l (%[palette],%[index].w*4),(%[dest])+\n\t"
            "subq.l #1,%[groups]\n\t"
            "bne.s 1b"
            : [dest] "+&a" (dest), [source] "+&a" (pixel), [index] "=&d" (index),
              [groups] "+&d" (groups)
            : [palette] "a" (colours)
            : "cc", "memory");
    }
    count &= 3u;
#endif
    for (unsigned x = 0; x < count; ++x) dest[x] = colours[pixel[x]];
}

static uint32_t gradient_colour(const XtrNativeStorage *state, uint32_t sky, uint32_t ground,
                                int distance, uint32_t base, XtrPixelFormat format)
{
    const uint32_t rgb = distance >= 0 && ground ?
        xtr_storage_peek32(state, ground + (uint32_t)min_int(distance, 255) * 4u) :
        sky ? xtr_storage_peek32(state, sky + (uint32_t)clamp(-distance - 1, 0, 255) * 4u) : base;
    return xtr_encode_pixel(0xff000000u | rgb, format);
}

void xtr_race_present_rgb_init(XtrRaceRgb *rgb, const XtrNativeStorage *state, XtrRaceCanvas canvas,
                                const uint32_t palette[256], XtrPixelFormat format)
{
    const uint32_t sky = xtr_storage_peek32(state, SKY_RAMP), ground = xtr_storage_peek32(state, GROUND_RAMP);
    const int height = canvas.output_height;
    const int horizon = height - canvas.road_rows, base = height - canvas.base_road_rows;
    for (unsigned i = 0; i < 256; ++i) rgb->colours[i] = xtr_encode_pixel(0xff000000u | palette[i], format);
    if (!height) return;

    /* Advance the quotient and remainder of (y - base) * HEIGHT / height.
       This preserves the rounded ramp positions when the output is taller. */
    int distance = gradient_distance(-base, height);
    int fraction = -base * HEIGHT - distance * height;
    const int step = HEIGHT / height, remainder = HEIGHT % height;
    int previous = INT32_MIN;
    uint32_t colour = 0;
    for (int y = 0; y < height; ++y) {
        const int ramp = y >= horizon ? max_int(0, distance) : distance;
        if (ramp != previous) {
            colour = gradient_colour(state, sky, ground, ramp, palette[PALETTE_SKY], format);
            previous = ramp;
        }
        rgb->gradient[y] = colour;
        distance += step;
        fraction += remainder;
        if (fraction >= height) {
            fraction -= height;
            ++distance;
        }
    }
}

void xtr_race_present_rgb_sky(XtrRaceRgb *rgb, const uint8_t *indexed, unsigned pitch,
                              unsigned sky_rows, unsigned clear_rows)
{
    rgb->solid_sky_rows = clear_rows;
    uint32_t *retained = rgb->retained_sky;
    if (retained)
        memset(retained + clear_rows, 0, (rgb->height - clear_rows) * sizeof *retained);
    for (unsigned y = 0; y < clear_rows; ++y) {
        const uint32_t gradient = rgb->gradient[y];
        if (retained && retained[y] == gradient) continue;
        fill(rgb->pixels + y * rgb->pitch, rgb->width, gradient);
        if (retained) retained[y] = gradient;
    }
    for (unsigned y = clear_rows; y < sky_rows; ++y) {
        rgb->colours[PALETTE_SKY] = rgb->gradient[y];
        expand_row(rgb->pixels + y * rgb->pitch, indexed + y * pitch, rgb->colours, rgb->width);
    }
}

static void raster_row(uint32_t *restrict dest, int count, const uint8_t *restrict pixel, bool double_x,
                       uint32_t *restrict colours, uint32_t default_sky, const XtrNativeStorage *state,
                       uint32_t sky, uint32_t ground, int distance, XtrPixelFormat format)
{
    colours[PALETTE_SKY] = gradient_colour(state, sky, ground, distance, default_sky, format);
    if (!pixel) fill(dest, (size_t)count, colours[PALETTE_SKY]);
    else if (double_x) {
        for (int x = 0; x < count; x += 2) dest[x] = dest[x + 1] = colours[pixel[x / 2]];
    } else {
        expand_row(dest, pixel, colours, (unsigned)count);
    }
}

static void draw_car(XtrUiCanvas out, const uint32_t *palette, const XtrNativeStorage *state,
                     const XtrRaceArt *art, uint32_t car, XtrChunkyBox view, int phase)
{
    const bool arena = (xtr_storage_peek16(state, XTR_PAUSE_RACE_TYPE) & 0x8000u) != 0;
    const int mode = (int16_t)xtr_storage_peek16(state, XTR_PAUSE_LAP_TIMES);
    const XtrHudValues hud = {
        (int16_t)xtr_storage_peek16(state, car + 0x9a), (int16_t)xtr_storage_peek16(state, car + 0x9c),
        xtr_storage_peek16(state, car + 0xaa), xtr_storage_peek16(state, car + 0xa2),
    };
    xtr_chunky_draw_canvas_hud(out, art->hud, hud, arena ? -1 : mode, view);
    if (arena) draw_scores(out, state, art, car, view, mode);
    if (phase <= -2 && (int16_t)xtr_storage_peek16(state, car + 0xb2) >= 0)
        draw_item(out, palette, state, art, car, view);
}

static XtrRacePresentResult draw_frame(const XtrNativeStorage *state, const XtrRaceArt *art,
                                      const uint8_t *pixels, size_t bytes, const XtrRaceCanvas *canvas,
                                      const uint32_t palette[256], uint32_t *frame, unsigned output_pitch,
                                      XtrPixelFormat format, bool overlay, uint32_t *retained_sky)
{
    const unsigned count = view_count(state);
    const int width = canvas ? canvas->output_width : WIDTH;
    const int pitch = output_pitch ? (int)output_pitch : width;
    const unsigned source_pitch = canvas ? xtr_race_canvas_pitch(canvas) : WIDTH;
    if (pitch < width || pitch > XTR_RACE_MAX_COLUMNS || (canvas && source_pitch < canvas->columns))
        return (XtrRacePresentResult){"invalid XTR framebuffer pitch", PUBLISHED_FIELD};
    const bool sampled = canvas && canvas->output_height;
    const int output_height = sampled ? canvas->output_height : HEIGHT;
    int scale = 1;
    while (scale * 2 * HEIGHT <= output_height) scale *= 2;
    const XtrUiCanvas ui = {frame, width, output_height, scale, pitch, format, retained_sky};
    const uint32_t black = xtr_encode_pixel(0xff000000u, format);
    _Alignas(XTR_CACHE_LINE) uint32_t colours[256];
    if (!overlay)
        for (unsigned i = 0; i < 256; ++i) colours[i] = xtr_encode_pixel(0xff000000u | palette[i], format);
    const uint32_t sky = xtr_storage_peek32(state, SKY_RAMP), ground = xtr_storage_peek32(state, GROUND_RAMP);
    const int phase = (int16_t)xtr_storage_peek16(state, START_PHASE);
    const unsigned light = xtr_storage_peek16(state, LIGHT_FRAME);
    const bool show_light = phase >= -1 && phase <= 4 && light < XTR_LIGHT_FRAMES;
    const int slide = ((int)xtr_storage_peek8(state, LIGHT_POSITION) - 0x40) * 2;
    const int horizon = xtr_storage_peek16(state, HORIZON_EXTENT);
    if (count > 1) {
        if (!canvas && bytes != XTR_CHUNKY_PIXELS)
            return (XtrRacePresentResult){"invalid XTR split-screen frame", PUBLISHED_FIELD};
        SplitView view;
        if (!split_view(state, count, &view))
            return (XtrRacePresentResult){"invalid XTR viewport layout", PUBLISHED_FIELD};
        const int sky_rows = max_int(0, (int)view.rows - horizon);
        const unsigned panel_height = sampled ? view.panel_height * (unsigned)output_height / HEIGHT : view.panel_height;
        const unsigned first_row = ((unsigned)output_height - count * panel_height) / 2;
        const int y_horizon = sampled ? (int)panel_height - canvas->road_rows :
                                        (int)view.panel_height * sky_rows / (int)view.rows;
        const int base_horizon = sampled ? (int)panel_height - canvas->base_road_rows : y_horizon;
        const unsigned local = xtr_storage_peek16(state, LOCAL_CAMERAS);
        const unsigned first = xtr_storage_peek16(state, 0x8e1416) ? xtr_storage_peek16(state, 0x8e1418) : 0;
        const bool double_x = canvas && canvas->columns * 2u == canvas->output_width;
        if (canvas && (canvas->count != count || canvas->rows != (sampled ? panel_height : view.rows) ||
                       ((unsigned)canvas->columns << double_x) != canvas->output_width))
            return (XtrRacePresentResult){"invalid XTR wide split-screen canvas", PUBLISHED_FIELD};
        if (canvas) {
            /* The panels cover the full width and will write every visible
               pixel between these two gutters. */
            const unsigned past_panels = first_row + count * panel_height;
            fill(frame, (size_t)first_row * pitch, black);
            fill(frame + (size_t)past_panels * pitch, ((unsigned)output_height - past_panels) * (size_t)pitch,
                 black);
        } else fill(frame, (size_t)pitch * output_height, black);
        for (unsigned i = 0; i < view.count; ++i) {
            const unsigned top = first_row + i * panel_height;
            const XtrChunkyBox box = {canvas ? 0 : (int)view.left, (int)top,
                                      canvas ? width : (int)view.panel_width, (int)panel_height};
            for (unsigned y = 0; !overlay && y < panel_height; ++y) {
                const unsigned start = (top + y) * (unsigned)pitch + (unsigned)box.left;
                const unsigned row = sampled ? y : y * view.rows / view.panel_height;
                const uint8_t *src = canvas ? canvas->pixels + (i * canvas->rows + row) * source_pitch :
                                             pixels + (top + y) * WIDTH + (unsigned)box.left;
                if (canvas && y < canvas->clear_sky_rows[i]) src = NULL;
                const int distance = (int)y - y_horizon;
                const int gradient = sampled ? sampled_gradient((int)y, y_horizon, base_horizon, output_height) : distance;
                raster_row(frame + start, box.width, src, double_x, colours, palette[PALETTE_SKY], state,
                           sky, ground, gradient, format);
            }
            if (show_light)
                draw_start_light(ui, art, box, light, slide, canvas != NULL, true);
            if (i < local)
                draw_car(ui, palette, state, art, CAR_BASE + (first + i) * CAR_STRIDE, box, phase);
        }
    } else {
        if (!canvas && (bytes > XTR_CHUNKY_PIXELS || bytes % WIDTH))
            return (XtrRacePresentResult){"invalid XTR single-screen frame", PUBLISHED_FIELD};
        const int height = xtr_storage_peek16(state, VIEW_HEIGHT);
        const int sky_rows = sampled ? output_height - canvas->road_rows :
            (height - horizon) * (xtr_storage_peek16(state, TALL_VIEW) ? 1 : 2);
        const int base_horizon = sampled ? output_height - canvas->base_road_rows : sky_rows;
        if (canvas && (canvas->count != 1 || canvas->columns != width ||
                       canvas->rows != (sampled ? height * output_height / HEIGHT : height)))
            return (XtrRacePresentResult){"invalid XTR wide single-screen canvas", PUBLISHED_FIELD};
        const int top = output_height - (canvas ? canvas->rows : (int)(bytes / WIDTH));
        const XtrChunkyBox box = {0, 0, width, output_height};
        const int clear = top + (canvas ? canvas->clear_sky_rows[0] : 0);
        for (int y = 0; !overlay && y < output_height; ++y) {
            const int distance = y - sky_rows;
            const int gradient = sampled ? sampled_gradient(y, sky_rows, base_horizon, output_height) : distance;
            raster_row(frame + y * pitch, width, y < clear ? NULL : pixels + (y - top) * source_pitch,
                       false, colours, palette[PALETTE_SKY], state, sky, ground, gradient, format);
        }
        if (show_light)
            draw_start_light(ui, art, box, light, slide, canvas != NULL, false);
        draw_car(ui, palette, state, art, CAR_BASE, box, phase);
    }
    if (xtr_storage_peek16(state, PAUSED) == 1) draw_options(ui, state);
    return (XtrRacePresentResult){0};
}

XtrRacePresentResult xtr_race_present_draw(const XtrNativeStorage *state, const XtrRaceArt *art,
                                           const uint8_t *pixels, size_t bytes, const uint32_t palette[256],
                                           uint32_t frame[XTR_CHUNKY_PIXELS])
{
    return draw_frame(state, art, pixels, bytes, NULL, palette, frame, 0, XTR_PIXEL_ARGB, false, NULL);
}

XtrRacePresentResult xtr_race_present_draw_canvas(const XtrNativeStorage *state, const XtrRaceArt *art,
                                                 XtrRaceCanvas canvas, const uint32_t palette[256], uint32_t *frame)
{
    return xtr_race_present_draw_pitched(state, art, canvas, palette, frame, 0);
}

XtrRacePresentResult xtr_race_present_draw_pitched(const XtrNativeStorage *state, const XtrRaceArt *art,
                                                  XtrRaceCanvas canvas, const uint32_t palette[256], uint32_t *frame,
                                                  unsigned pitch)
{
    return xtr_race_present_draw_format(state, art, canvas, palette, frame, pitch, XTR_PIXEL_ARGB);
}

XtrRacePresentResult xtr_race_present_draw_format(const XtrNativeStorage *state, const XtrRaceArt *art,
                                                 XtrRaceCanvas canvas, const uint32_t palette[256], uint32_t *frame,
                                                 unsigned pitch, XtrPixelFormat format)
{
    if (!canvas.pixels || canvas.output_width < WIDTH ||
        (canvas.output_width == WIDTH && !canvas.output_height) ||
        canvas.output_width > XTR_RACE_MAX_COLUMNS || canvas.output_height > XTR_RACE_MAX_ROWS)
        return (XtrRacePresentResult){"invalid XTR wide canvas width", PUBLISHED_FIELD};
    return draw_frame(state, art, canvas.pixels, 0, &canvas, palette, frame, pitch, format, false, NULL);
}

XtrRacePresentResult xtr_race_present_rgb_overlay(const XtrNativeStorage *state, const XtrRaceArt *art,
                                                  XtrRaceCanvas canvas, const uint32_t palette[256],
                                                  XtrRaceRgb *rgb, XtrPixelFormat format)
{
    return draw_frame(state, art, canvas.pixels, 0, &canvas, palette, rgb->pixels, rgb->pitch, format, true, rgb->retained_sky);
}
