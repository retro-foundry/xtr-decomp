#include "race_present.h"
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

static int min(int a, int b) { return a < b ? a : b; }
static int max(int a, int b) { return a > b ? a : b; }
static int clamp(int x, int from, int to) { return max(from, min(to, x)); }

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
    const unsigned scaled = rows * (xtr_storage_peek16(state, TALL_VIEW) ? 1u : 2u);
    const unsigned panel_height = scaled < HEIGHT / count ? scaled : HEIGHT / count;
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

static void draw_light(uint32_t *frame, int pitch, const XtrRaceArt *art, XtrChunkyBox view,
                       unsigned light, int left, int top)
{
    const uint8_t *pixels = art->lights + light * XTR_LIGHT_WIDTH * XTR_LIGHT_HEIGHT;
    const int first = max(0, view.left - left);
    const int end = min(XTR_LIGHT_WIDTH, view.left + view.width - left);
    for (int y = max(0, view.top - top); y < XTR_LIGHT_HEIGHT && top + y < view.top + view.height; ++y)
        for (int x = first; x < end; ++x) {
            const unsigned colour = pixels[y * XTR_LIGHT_WIDTH + x];
            if (colour && colour < XTR_LIGHT_COLOURS)
                frame[(top + y) * pitch + left + x] = 0xff000000u | art->light_palette[colour];
        }
}

static void draw_start_light(uint32_t *frame, int pitch, const XtrRaceArt *art, XtrChunkyBox view,
                             unsigned light, int slide, bool wide, bool split)
{
    const int centre = view.left + (view.width - XTR_LIGHT_WIDTH) / 2;
    if (wide) {
        /* Keep the original slide phase, but bring the lights down from
           the top of this viewport rather than across the track. */
        draw_light(frame, pitch, art, view, light, centre, view.top + 8 + min(0, slide));
    } else {
        draw_light(frame, pitch, art, view, light, split ? centre : slide, split ? view.top + view.height / 4 : 64);
    }
}

static void score_digit(uint32_t *frame, int pitch, const uint8_t *digits, XtrChunkyBox view,
                        unsigned glyph, int x, int y, bool alternate)
{
    const uint8_t *pixels = digits + glyph * 64u;
    const int right = view.left + view.width;
    for (int j = 0; j < 8 && y + j < view.top + view.height; ++j)
        for (int i = 0; i < 8; ++i) {
            const uint8_t c = pixels[j * 8 + i];
            if (c >= 2 && x + i >= 0 && x + i < right)
                frame[(y + j) * pitch + x + i] = alternate || c == 2 ? 0xffffaa00u : 0xfff9f9f9u;
        }
}

static void draw_scores(uint32_t *frame, int pitch, const XtrNativeStorage *state, const XtrRaceArt *art,
                        uint32_t car, XtrChunkyBox view, int mode)
{
    if (mode < 0) return;
    const uint8_t *digits = art->hud + XTR_HUD_LABEL_BYTES;
    const int right = view.left + view.width, top = view.top;
    const int total = (int16_t)xtr_storage_peek16(state, car + 0xe0);
    const unsigned magnitude = (unsigned)(total < 0 ? -total : total);
    if (total < 0) score_digit(frame, pitch, digits, view, 11, right - 32, top + 1, true);
    score_digit(frame, pitch, digits, view, magnitude / 100 % 10, right - 24, top + 1, total < 0);
    score_digit(frame, pitch, digits, view, magnitude / 10 % 10, right - 16, top + 1, total < 0);
    score_digit(frame, pitch, digits, view, magnitude % 10, right - 8, top + 1, total < 0);
    const unsigned count = xtr_storage_peek16(state, 0x8e1422);
    if (!mode || !count || count > 8) return;
    const unsigned seat = xtr_storage_peek16(state, car + 0x32);
    const uint32_t layout = 0x90fa20u + (count - 1u) * 32u;
    for (unsigned i = 0; i < count; ++i) {
        const int cell = (int16_t)xtr_storage_peek16(state, layout + 2 * i);
        if (cell < 0) continue;
        const bool alternate = xtr_storage_peek16(state, layout + 16 + 2 * i) != 0;
        const unsigned score = xtr_storage_peek8(state, car + 0xd0 + i);
        const int x = right - (4 - (cell & 15)) * 8;
        const int y = top + cell / 16;
        const bool empty = i == seat || (score & 0x80u);
        score_digit(frame, pitch, digits, view, empty ? 11 : score % 10, x, y, alternate);
        score_digit(frame, pitch, digits, view, empty ? 11 : score / 10, x - 8, y, alternate);
    }
}

static void draw_item(uint32_t *frame, int pitch, const uint32_t *palette, const XtrNativeStorage *state,
                      const XtrRaceArt *art, uint32_t player, XtrChunkyBox view)
{
    const int item = (int16_t)xtr_storage_peek16(state, player + 0x2c);
    if (!item || item < -XTR_ITEM_TYPES || item > XTR_ITEM_TYPES) return;
    if (item < 0 && ((xtr_storage_peek8(state, 0x8e14b9) & 2u) ||
                    (item == -5 && xtr_storage_peek16(state, player + 0x20) == 21))) return;
    const int index = item < 0 ? XTR_ITEM_TYPES - item - 1 : item - 1;
    const uint8_t *icon = art->items + index * XTR_ITEM_WIDTH * XTR_ITEM_HEIGHT;
    for (int y = 0; y < XTR_ITEM_HEIGHT && y + 1 < view.height; ++y)
        for (int x = 0; x < XTR_ITEM_WIDTH; ++x) {
            const unsigned colour = icon[y * XTR_ITEM_WIDTH + x];
            if (colour) frame[(view.top + y + 1) * pitch + view.left + 8 + x] = 0xff000000u | palette[colour];
        }
}

static uint8_t pause_text_byte(const void *context, uint32_t address)
{
    return xtr_storage_peek8(context, address);
}

static void draw_options(uint32_t *frame, int pitch, const XtrNativeStorage *state)
{
    enum { top = 104 };
    const int left = (pitch - 128) / 2;
    const uint32_t dark = 0xff0f0000u, light = 0xfff0fdf0u, selected = 0xfff0a200u;
    for (int y = 0; y <= 48; ++y)
        for (int x = 0; x < 128; ++x) {
            if ((y == 0 && x == 127) || (y == 48 && x == 0)) continue;
            const bool border = y && x && (y >= 47 || y <= 2 || x <= 2 || x >= 126);
            frame[(top + y) * pitch + left + x] = border ? light : dark;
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
                        frame[(top + row * 6 + y) * pitch + left + column * 4 + x] =
                            row == selection ? selected : light;
            }
        }
}

static void raster_row(uint32_t *dest, int count, const uint8_t *pixel, bool double_x, const uint32_t *palette,
                       const XtrNativeStorage *state, uint32_t sky, uint32_t ground, int distance)
{
    const uint32_t gradient = distance >= 0 && ground ?
        xtr_storage_peek32(state, ground + (uint32_t)min(distance, 255) * 4u) :
        sky ? xtr_storage_peek32(state, sky + (uint32_t)clamp(-distance - 1, 0, 255) * 4u) : palette[PALETTE_SKY];
    const uint32_t backdrop = 0xff000000u | (gradient & 0xffffffu);
    for (int x = 0; x < count; ++x) {
        const unsigned index = pixel ? pixel[x >> double_x] : PALETTE_SKY;
        dest[x] = index == PALETTE_SKY ? backdrop : 0xff000000u | palette[index];
    }
}

static void draw_car(uint32_t *frame, int pitch, const uint32_t *palette, const XtrNativeStorage *state,
                     const XtrRaceArt *art, uint32_t car, XtrChunkyBox view, int phase)
{
    const bool arena = (xtr_storage_peek16(state, XTR_PAUSE_RACE_TYPE) & 0x8000u) != 0;
    const int mode = (int16_t)xtr_storage_peek16(state, XTR_PAUSE_LAP_TIMES);
    const XtrHudValues hud = {
        (int16_t)xtr_storage_peek16(state, car + 0x9a), (int16_t)xtr_storage_peek16(state, car + 0x9c),
        xtr_storage_peek16(state, car + 0xaa), xtr_storage_peek16(state, car + 0xa2),
    };
    xtr_chunky_draw_canvas_hud(frame, pitch, art->hud, hud, arena ? -1 : mode, view);
    if (arena) draw_scores(frame, pitch, state, art, car, view, mode);
    if (phase <= -2 && (int16_t)xtr_storage_peek16(state, car + 0xb2) >= 0)
        draw_item(frame, pitch, palette, state, art, car, view);
}

static XtrRacePresentResult draw_frame(const XtrNativeStorage *state, const XtrRaceArt *art,
                                      const uint8_t *pixels, size_t bytes, const XtrRaceCanvas *canvas,
                                      const uint32_t palette[256], uint32_t *frame)
{
    const unsigned count = view_count(state);
    const int pitch = canvas ? canvas->output_width : WIDTH;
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
        const int sky_rows = max(0, (int)view.rows - horizon);
        const int y_horizon = (int)view.panel_height * sky_rows / (int)view.rows;
        const unsigned local = xtr_storage_peek16(state, LOCAL_CAMERAS);
        const unsigned first = xtr_storage_peek16(state, 0x8e1416) ? xtr_storage_peek16(state, 0x8e1418) : 0;
        const bool double_x = canvas && canvas->columns * 2u == canvas->output_width;
        if (canvas && (canvas->count != count || canvas->rows != view.rows ||
                       ((unsigned)canvas->columns << double_x) != canvas->output_width))
            return (XtrRacePresentResult){"invalid XTR wide split-screen canvas", PUBLISHED_FIELD};
        for (int i = 0; i < pitch * HEIGHT; ++i) frame[i] = 0xff000000u;
        for (unsigned i = 0; i < view.count; ++i) {
            const unsigned top = view.top + i * view.panel_height;
            const XtrChunkyBox box = {canvas ? 0 : (int)view.left, (int)top,
                                      canvas ? pitch : (int)view.panel_width, (int)view.panel_height};
            for (unsigned y = 0; y < view.panel_height; ++y) {
                const unsigned start = (top + y) * (unsigned)pitch + (unsigned)box.left;
                const unsigned row = y * view.rows / view.panel_height;
                const uint8_t *src = canvas ? canvas->pixels + (i * view.rows + row) * canvas->columns : pixels + start;
                raster_row(frame + start, box.width, src, double_x, palette, state, sky, ground, (int)y - y_horizon);
            }
            if (show_light)
                draw_start_light(frame, pitch, art, box, light, slide, canvas != NULL, true);
            if (i < local)
                draw_car(frame, pitch, palette, state, art, CAR_BASE + (first + i) * CAR_STRIDE, box, phase);
        }
    } else {
        if (!canvas && (bytes > XTR_CHUNKY_PIXELS || bytes % WIDTH))
            return (XtrRacePresentResult){"invalid XTR single-screen frame", PUBLISHED_FIELD};
        const int height = xtr_storage_peek16(state, VIEW_HEIGHT);
        const int sky_rows = (height - horizon) * (xtr_storage_peek16(state, TALL_VIEW) ? 1 : 2);
        if (canvas && (canvas->count != 1 || canvas->columns != pitch || canvas->rows != height))
            return (XtrRacePresentResult){"invalid XTR wide single-screen canvas", PUBLISHED_FIELD};
        const int top = HEIGHT - (canvas ? canvas->rows : (int)(bytes / WIDTH));
        const XtrChunkyBox box = {0, 0, pitch, HEIGHT};
        for (int y = 0; y < HEIGHT; ++y)
            raster_row(frame + y * pitch, pitch, y < top ? NULL : pixels + (y - top) * pitch,
                       false, palette, state, sky, ground, y - sky_rows);
        if (show_light)
            draw_start_light(frame, pitch, art, box, light, slide, canvas != NULL, false);
        draw_car(frame, pitch, palette, state, art, CAR_BASE, box, phase);
    }
    if (xtr_storage_peek16(state, PAUSED) == 1) draw_options(frame, pitch, state);
    return (XtrRacePresentResult){0};
}

XtrRacePresentResult xtr_race_present_draw(const XtrNativeStorage *state, const XtrRaceArt *art,
                                           const uint8_t *pixels, size_t bytes, const uint32_t palette[256],
                                           uint32_t frame[XTR_CHUNKY_PIXELS])
{
    return draw_frame(state, art, pixels, bytes, NULL, palette, frame);
}

XtrRacePresentResult xtr_race_present_draw_canvas(const XtrNativeStorage *state, const XtrRaceArt *art,
                                                 XtrRaceCanvas canvas, const uint32_t palette[256], uint32_t *frame)
{
    if (!canvas.pixels || canvas.output_width <= WIDTH || canvas.output_width > XTR_RACE_MAX_COLUMNS)
        return (XtrRacePresentResult){"invalid XTR wide canvas width", PUBLISHED_FIELD};
    return draw_frame(state, art, canvas.pixels, 0, &canvas, palette, frame);
}
