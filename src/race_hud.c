#include "race_hud.h"

#include <string.h>

enum {
    CAR_BASE = 0x8e16da, CAR_SIZE = 0xe2, EXTRA_CAR = 0x8e1dea, EXTRA_ACTIVE = 0x8e1ecc,
    CAR_INDEX = 0x32, CURRENT_ITEM = 0x2c, LAST_ITEM = 0x2e, ITEM_STATE = 0x20, ITEM_HIDDEN = 0xb2,
    LAP_TIME = 0x9a, LAST_LAP = 0x9c, SHOWN_LAP_TIME = 0x9e,
    LAP = 0xa2, SHOWN_LAP = 0xa4, PLACE = 0xaa, SHOWN_PLACE = 0xac,
    SCORES = 0xd0, SHOWN_SCORES = 0xd8, TOTAL_SCORE = 0xe0,
    LINK_OFFSET = 0x8e1416, FIRST_DRIVER = 0x8e1418, LOCAL_VIEWS = 0x8e141c, CAR_COUNT = 0x8e1422,
    VIEW_ROWS = 0x8e142c, DISPLAY_MODE = 0x8e143c, REDRAW = 0x8e1476, BLINK = 0x8e14b9,
    COUNTDOWN = 0x90ecc4, RACE_TYPE = 0x8e1540, RACE_LAPS = 0x8e1522,
    DISPLAY0 = 0x8e1494, DISPLAY1 = 0x8e1490, DISPLAY_TEXT = 0x8e148c, VIEW_PTRS = 0x8e1498,
    DECIMAL = 0x8e146e, TIME_PART = 0x8e150a, ROW_BYTES = 16,
    CLOCK_FONT = 0x8fee4c, ALT_FONT = 0x8fee59, FONT_ROW = 52,
    ITEM_ART = 0x8ffc6c, ACTIVE_ITEM_ART = ITEM_ART + 0x960, LAP_ART = 0x8ff3ec,
    VIEW_PLACE_ART = 0x8fefec, SUMMARY_PLACE_ART = 0x90217c, SUMMARY_STRIP = 0x901f34,
    ARENA_LAYOUTS = 0x90fa20, LAYOUT_SIZE = 32, MAX_CARS = 8,
};

typedef struct {
    XtrEffectMemory memory;
    uint32_t first, second, text;
    uint16_t rows, cars, display_mode;
    bool redraw, lights_out, blink;
} HudView;

static uint8_t *span(const HudView *v, uint32_t address, uint32_t size);
static uint16_t read_word(const HudView *v, uint32_t address);
static uint32_t read_long(const HudView *v, uint32_t address);
static void write_long(const HudView *v, uint32_t address, uint32_t value);

/* Refresh the retained guest status sheet. Native presentation reads the
 * SDL atlas instead, so this is a byte copy for remaining callers. */
bool xtr_stage_race_status_art(XtrEffectMemory memory, uint32_t scratch, XtrStatusArt *art)
{
    enum { PLANES = 6, ROW_BYTES = 40, ICON_ROWS = 40, BLANK_ROWS = 28, CELL = 3, ROW_BANK = 0x640 };
    HudView view = {.memory = memory};
    const unsigned count = read_word(&view, CAR_COUNT);
    if (!count || count > MAX_CARS) return false;
    const uint32_t base = read_long(&view, 0xf1b8);
    if (!base || !scratch) return false;
    uint8_t ids[MAX_CARS];
    for (unsigned i = 0; i < count; ++i) {
        const unsigned id = read_word(&view, CAR_BASE + i * CAR_SIZE + 0x30);
        if (id >= MAX_CARS) return false;
        ids[i] = (uint8_t)id;
    }
    uint8_t *dst = span(&view, base, XTR_STATUS_ART_BYTES);
    uint8_t *copy = span(&view, scratch, XTR_STATUS_ART_BYTES);
    const uint8_t *blank = span(&view, XTR_STATUS_BLANK, BLANK_ROWS * PLANES * CELL);
    memcpy(copy, dst, XTR_STATUS_ART_BYTES);
    for (unsigned car = 0; car < MAX_CARS; ++car)
        for (unsigned row = 0; row < (car < count ? ICON_ROWS : BLANK_ROWS); ++row)
            for (unsigned bank = 0; bank < PLANES; ++bank) {
                const unsigned offset = row * ROW_BYTES + bank * ROW_BANK;
                const uint8_t *src = car < count ? copy + offset + 2 + CELL * ids[car] :
                                                   blank + (row * PLANES + bank) * CELL;
                memcpy(dst + offset + 2 + CELL * car, src, CELL);
            }
    write_long(&view, 0x901f30, scratch);
    write_long(&view, SUMMARY_STRIP, base + 0x4b2);
    write_long(&view, 0x901f38, base + 0x165);
    *art = (XtrStatusArt){
        .best = base + 0x165,
        .last_source = count == MAX_CARS ? scratch + 2 + CELL * ids[count - 1] + ICON_ROWS * ROW_BYTES :
                                           XTR_STATUS_BLANK + BLANK_ROWS * PLANES * CELL,
        .last_destination = base + 2 + CELL * (MAX_CARS - 1) +
                            (count == MAX_CARS ? ICON_ROWS : BLANK_ROWS) * ROW_BYTES,
        .next_car = CAR_BASE + count * CAR_SIZE,
        .last_column = (uint16_t)(CELL * ids[count - 1]),
        .blank_columns = (uint16_t)(MAX_CARS - count),
    };
    return true;
}

static uint8_t *span(const HudView *v, uint32_t address, uint32_t size)
{
    return v->memory.memory(v->memory.context, address, size);
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint16_t read_word(const HudView *v, uint32_t address)
{
    return word(span(v, address, 2));
}

static uint32_t read_long(const HudView *v, uint32_t address)
{
    const uint8_t *p = span(v, address, 4);
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void write_word(const HudView *v, uint32_t address, uint16_t value)
{
    set_word(span(v, address, 2), value);
}

static void write_long(const HudView *v, uint32_t address, uint32_t value)
{
    uint8_t *p = span(v, address, 4);
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static uint32_t row_offset(const HudView *v, unsigned from_bottom)
{
    return (uint32_t)signed_word((uint16_t)((v->rows - from_bottom) * ROW_BYTES));
}

/* These work buffers are still shared with untranslated Race consumers.
 * This copies authored bytes only. SDL composes its HUD from chunky art. */
static void stripe(const HudView *v, uint32_t first, uint32_t second, unsigned rows, unsigned lane_bytes,
                   uint32_t art, unsigned art_stride, unsigned art_plane, bool paired)
{
    const unsigned lanes = paired ? 4 : 2;
    const unsigned canvas_bytes = (rows - 1) * ROW_BYTES + 8 + lane_bytes;
    uint8_t *front = span(v, first, canvas_bytes);
    uint8_t *back = paired ? span(v, second, canvas_bytes) : NULL;
    const uint8_t *source = art ? span(v, art, (rows - 1) * art_stride + (lanes - 1) * art_plane + lane_bytes) : NULL;
    for (unsigned i = 0; i < rows; ++i) {
        uint8_t *to = front + i * ROW_BYTES;
        uint8_t *other = paired ? back + i * ROW_BYTES : NULL;
        const uint8_t *from = source ? source + i * art_stride : NULL;
        if (from) {
            memcpy(to, from, lane_bytes);
            memcpy(to + 8, from + art_plane, lane_bytes);
            if (paired) {
                memcpy(other, from + 2 * art_plane, lane_bytes);
                memcpy(other + 8, from + 3 * art_plane, lane_bytes);
            }
        } else {
            memset(to, 0, lane_bytes);
            memset(to + 8, 0, lane_bytes);
            if (paired) {
                memset(other, 0, lane_bytes);
                memset(other + 8, 0, lane_bytes);
            }
        }
    }
}

static void glyph(const HudView *v, uint32_t dest, uint32_t font, unsigned symbol)
{
    if (symbol == 10 && font == CLOCK_FONT) symbol += 13;
    stripe(v, dest, 0, 8, 1, font + symbol, FONT_ROW, 26, false);
}

void xtr_write_race_decimal5(uint8_t digits[5], uint16_t value)
{
    /* The original staged decimal divisor table is at $8ddc48. */
    static const unsigned places[4] = {10000, 1000, 100, 10};
    unsigned remaining = value;
    for (unsigned i = 0; i < 4; ++i) {
        digits[i] = (uint8_t)('0' + remaining / places[i]);
        remaining %= places[i];
    }
    digits[4] = (uint8_t)('0' + remaining);
}

static const uint8_t *decimal(const HudView *v, uint32_t dest, uint16_t value)
{
    uint8_t *digits = span(v, dest, 5);
    xtr_write_race_decimal5(digits, value);
    return digits;
}

bool xtr_update_best_lap_strip(XtrEffectMemory memory, XtrBestLapStrip *strip)
{
    enum {
        BEST_TICKS = 0x8e1520, BEST_STRIP = 0x901f38, BEST_FONT = 0x901f3c,
        GLYPHS = 8, GLYPH_ROWS = 6, COLOUR_LANES = 8, FONT_LANE_BYTES = 12,
        FONT_ROW_BYTES = 96, SCREEN_ROW_BYTES = 1600, SCREEN_LANE_BYTES = 40,
    };
    const HudView view = {.memory = memory};
    const uint32_t right = read_long(&view, BEST_STRIP);
    if (right < GLYPHS) return false;
    const bool arena = signed_word(read_word(&view, RACE_TYPE)) < 0;
    uint8_t symbols[GLYPHS] = {11, 11, 10, 11, 11, 10, 11, 11};
    if (!arena) {
        const uint16_t time = read_word(&view, BEST_TICKS);
        const uint16_t seconds = (uint16_t)(time / 100u);
        const uint16_t minutes = (uint16_t)(seconds / 60u);
        const uint16_t parts[] = {(uint16_t)(time % 100u), (uint16_t)(seconds % 60u), minutes};
        for (unsigned part = 0; part < 3; ++part) {
            write_word(&view, TIME_PART, part == 0 ? seconds : minutes);
            const uint8_t *digits = decimal(&view, DECIMAL, parts[part]);
            symbols[part * 3] = (uint8_t)(digits[4] - '0');
            symbols[part * 3 + 1] = (uint8_t)(digits[3] - '0');
        }
    }

    /* Keep the authored strip bytes shared with the old Race workspace.
     * This is a copy of the encoded glyph atlas, not a device render. */
    uint8_t last = 0;
    for (unsigned col = 0; col < GLYPHS; ++col)
        for (unsigned row = 0; row < GLYPH_ROWS; ++row)
            for (unsigned lane = 0; lane < COLOUR_LANES; ++lane) {
                last = *span(&view, BEST_FONT + symbols[col] + FONT_ROW_BYTES * row + FONT_LANE_BYTES * lane, 1);
                *span(&view, right - col + SCREEN_ROW_BYTES * row + SCREEN_LANE_BYTES * lane, 1) = last;
            }
    *strip = (XtrBestLapStrip){right - GLYPHS,
                              BEST_FONT + symbols[GLYPHS - 1] + FONT_ROW_BYTES * GLYPH_ROWS,
                              right - (GLYPHS - 1) + SCREEN_ROW_BYTES * GLYPH_ROWS,
                              symbols[GLYPHS - 1], last, arena};
    return true;
}

static void draw_digits(const HudView *v, uint32_t dest, uint32_t font, const uint8_t *digits, unsigned count)
{
    while (count--) glyph(v, dest--, font, (unsigned)(*--digits - '0'));
}

static void lap_clock(const HudView *v, uint16_t ticks, uint32_t dest, uint32_t font, bool redraw)
{
    if (signed_word(ticks) < 0) {
        static const uint8_t blank[] = {12, 12, 10, 12, 12, 10, 12, 12};
        for (unsigned i = 0; i < sizeof blank; ++i) glyph(v, dest - i, font, blank[i]);
        return;
    }
    const unsigned seconds = ticks / 100u, fraction = ticks % 100u;
    write_word(v, TIME_PART, (uint16_t)seconds);
    draw_digits(v, dest, font, decimal(v, DECIMAL, (uint16_t)fraction) + 5, 2);
    if (fraction && redraw) return;
    glyph(v, dest - 2, font, 10);
    write_word(v, TIME_PART, (uint16_t)(seconds / 60u));
    draw_digits(v, dest - 3, font, decimal(v, DECIMAL, (uint16_t)(seconds % 60u)) + 5, 2);
    glyph(v, dest - 5, font, 10);
    draw_digits(v, dest - 6, font, decimal(v, DECIMAL, (uint16_t)(seconds / 60u)) + 5, 2);
}

static uint16_t changed_place(uint8_t *car)
{
    const uint16_t place = word(car + PLACE);
    if (!place || place == word(car + SHOWN_PLACE)) return 0;
    set_word(car + SHOWN_PLACE, place);
    return place;
}

static void view_place(const HudView *v, uint16_t place)
{
    stripe(v, v->text + row_offset(v, 18), 0, 16, 4,
           VIEW_PLACE_ART + 4u * (uint32_t)signed_word((uint16_t)(place - 1)), 64, 32, false);
}

static void summary_place(const HudView *v, uint16_t car_index, uint16_t place)
{
    const uint16_t dest_column = (uint16_t)(3u * car_index);
    const uint16_t art_column = (uint16_t)(3u * (place - 1u));
    const uint32_t dest = read_long(v, SUMMARY_STRIP) + (uint32_t)signed_word(dest_column);
    const uint32_t art = SUMMARY_PLACE_ART + (uint32_t)signed_word(art_column);
    uint8_t *to = span(v, dest, 6 * 40 + 3);
    const uint8_t *from = span(v, art, 6 * 24 + 3);
    for (unsigned i = 0; i < 7; ++i) memcpy(to + i * 40, from + i * 24, 3);
}

static void item_icon(const HudView *v, uint16_t item)
{
    uint32_t art = 0;
    if (item) {
        const bool active = signed_word(item) < 0;
        const uint16_t index = (uint16_t)((active ? 0u - item : item) - 1u);
        art = (active ? ACTIVE_ITEM_ART : ITEM_ART) + 2u * (uint32_t)signed_word(index);
    }
    stripe(v, v->first + 17, v->second + 17, 15, 2, art, 160, 40, true);
}

static void driver_item(const HudView *v, uint8_t *car)
{
    if (!v->lights_out || signed_word(word(car + ITEM_HIDDEN)) < 0) return;
    uint16_t item = word(car + CURRENT_ITEM);
    if (signed_word(item) < 0) {
        set_word(car + LAST_ITEM, item);
        if (v->blink) item = 0;
    } else {
        if (item == word(car + LAST_ITEM)) return;
        set_word(car + LAST_ITEM, item);
    }
    if (item != (uint16_t)-5 || word(car + ITEM_STATE) != 21) item_icon(v, item);
}

static void lap_icon(const HudView *v, uint8_t *car, bool extra)
{
    uint16_t lap = word(car + LAP);
    if (lap == word(car + SHOWN_LAP)) return;
    set_word(car + SHOWN_LAP, lap);
    const bool finished = signed_word(lap) > (extra ? signed_word(read_word(v, RACE_LAPS)) : 11);
    if (finished && extra && v->cars != 1) {
        const int32_t place = signed_word(word(car + PLACE));
        lap = place == 1 ? 12 : place <= 3 ? 13 : 14;
    }
    uint32_t offset = row_offset(v, 18) + 1;
    stripe(v, v->first + offset, v->second + offset, 16, 2,
           LAP_ART + 2u * (uint32_t)signed_word(lap), 136, 34, true);
    if (finished || v->redraw) {
        offset = row_offset(v, 25);
        stripe(v, v->first + offset, v->second + offset, 6, 4,
               finished ? 0 : LAP_ART + 0x564, 136, 34, true);
    }
}

static void ranked_view(const HudView *v, uint8_t *car)
{
    const uint16_t last = word(car + LAST_LAP);
    if (last != word(car + SHOWN_LAP_TIME)) {
        set_word(car + SHOWN_LAP_TIME, last);
        if (signed_word(v->display_mode) > 0) lap_clock(v, last, v->text + 0xa3, ALT_FONT, false);
    }
    if (signed_word(v->display_mode) >= 0) {
        const uint16_t current = word(car + LAP_TIME);
        if (signed_word(current) < 0 || current > 350 || signed_word(word(car + SHOWN_LAP_TIME)) < 0)
            lap_clock(v, current, v->text + 19, CLOCK_FONT, v->redraw);
    }
    const uint16_t place = changed_place(car);
    if (place) {
        view_place(v, place);
        summary_place(v, word(car + CAR_INDEX), place);
    }
    if (v->lights_out && signed_word(word(car + ITEM_HIDDEN)) >= 0) {
        lap_icon(v, car, false);
        driver_item(v, car);
    }
}

static void arena_total(const HudView *v, const uint8_t *car)
{
    const uint16_t total = word(car + TOTAL_SCORE);
    const bool negative = signed_word(total) < 0;
    const uint32_t font = negative ? ALT_FONT : CLOCK_FONT;
    const uint32_t dest = v->text + 19;
    *span(v, DECIMAL, 1) = negative ? '<' : 0;
    draw_digits(v, dest, font, decimal(v, DECIMAL + 1, (uint16_t)(negative ? 0u - total : total)) + 5, 3);
    if (negative) glyph(v, dest - 3, font, '<' - '0');
    else stripe(v, dest - 3, 0, 8, 1, 0, 0, 0, false);
}

static void arena_view(const HudView *v, uint8_t *car, uint32_t layout)
{
    bool show_total = false;
    if (v->redraw) memset(car + SHOWN_SCORES, 0xff, MAX_CARS);
    if (signed_word(v->display_mode) > 0) {
        const unsigned driver = word(car + CAR_INDEX);
        for (unsigned i = 0; i < MAX_CARS; ++i) {
            const uint8_t score = car[SCORES + i];
            if (score == car[SHOWN_SCORES + i]) continue;
            car[SHOWN_SCORES + i] = score;
            const int32_t x = signed_word(read_word(v, layout + 2 * i));
            if (i >= 2 && x < 0) continue;
            const uint32_t dest = v->text + (uint32_t)x;
            const uint32_t font = CLOCK_FONT + (uint32_t)signed_word(read_word(v, layout + 16 + 2 * i));
            if (i == driver || (score & 0x80u)) {
                glyph(v, dest, font, 12);
                glyph(v, dest - 1, font, 12);
            } else {
                draw_digits(v, dest, font, decimal(v, DECIMAL, score) + 5, 2);
            }
            show_total = true;
        }
    } else if (!v->display_mode) {
        /* The original aggregate-only view compares adjacent score bytes,
         * including the byte after the last driver's slot. */
        for (unsigned i = v->cars; i; --i) {
            if (car[SCORES + i - 1] == car[SCORES + i]) continue;
            show_total = true;
            break;
        }
    }
    if (show_total) arena_total(v, car);
    const uint16_t place = changed_place(car);
    if (place) {
        view_place(v, place);
        summary_place(v, word(car + CAR_INDEX), place);
    }
    driver_item(v, car);
}

static void extra_view(const HudView *v, bool arena)
{
    uint8_t *car = span(v, EXTRA_CAR, CAR_SIZE);
    const uint16_t place = changed_place(car);
    if (place) view_place(v, place);
    if (!v->lights_out) return;
    if (!arena) lap_icon(v, car, true);
    if (v->redraw && (!arena || signed_word(word(car + ITEM_HIDDEN)) >= 0))
        item_icon(v, 18);
}

bool xtr_update_race_hud(XtrEffectMemory memory, XtrHudUpdate *update)
{
    HudView v = {
        .memory = memory,
    };
    v.cars = read_word(&v, CAR_COUNT);
    const uint16_t views = read_word(&v, LOCAL_VIEWS);
    if (!v.cars || v.cars > MAX_CARS || !views || views > MAX_CARS) return false;
    const unsigned first_driver = read_word(&v, LINK_OFFSET) ? read_word(&v, FIRST_DRIVER) : 0;
    if (first_driver + views > MAX_CARS) return false;
    v.rows = read_word(&v, VIEW_ROWS);
    const uint32_t stride = (uint16_t)(v.rows * ROW_BYTES);
    const bool arena = signed_word(read_word(&v, RACE_TYPE)) < 0;
    v.display_mode = read_word(&v, DISPLAY_MODE);
    v.redraw = read_word(&v, REDRAW) != 0;
    v.lights_out = signed_word(read_word(&v, COUNTDOWN)) <= -2;
    v.blink = (*span(&v, BLINK, 1) & 2u) != 0;
    v.first = read_long(&v, DISPLAY0);
    v.second = read_long(&v, DISPLAY1);
    v.text = read_long(&v, DISPLAY_TEXT) + 4;
    const uint32_t layout = ARENA_LAYOUTS + LAYOUT_SIZE * (v.cars - 1u);
    for (unsigned i = 0; i < views; ++i) {
        uint8_t *car = span(&v, CAR_BASE + CAR_SIZE * (first_driver + i), CAR_SIZE);
        if (arena) arena_view(&v, car, layout);
        else ranked_view(&v, car);
        v.first += stride;
        v.second += stride;
        v.text += stride;
    }
    write_long(&v, VIEW_PTRS, v.first);
    write_long(&v, VIEW_PTRS + 4, v.second);
    write_long(&v, VIEW_PTRS + 8, v.text);
    if (read_word(&v, EXTRA_ACTIVE)) extra_view(&v, arena);
    for (unsigned i = 0; i < v.cars; ++i) {
        const uint16_t place = changed_place(span(&v, CAR_BASE + CAR_SIZE * i, CAR_SIZE));
        if (place) summary_place(&v, (uint16_t)i, place);
    }
    write_word(&v, REDRAW, 0);
    *update = (XtrHudUpdate){.next_car = CAR_BASE + CAR_SIZE * (uint32_t)v.cars, .car_count = v.cars, .arena = arena};
    return true;
}
