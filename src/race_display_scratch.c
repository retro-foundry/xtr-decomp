#include "race_display_scratch.h"
#include "race_palette.h"

#include <string.h>

enum {
    HEIGHT = 0x8e142a, STRIP_ROWS = 0x8e142c, TOTAL_ROWS = 0x8e142e, TALL = 0x8e1432,
    QUARTER_WIDTH = 0x8e1434, PROFILE = 0x8e143e, DISPLAY_PLANES = 0x8e1454, DISPLAY_ROWS = 0x8e1458,
    MARKER_MODE = 0x8e1464, PLANE_SPAN = 0x8e1466, STRIP_FIRST = 0x8e1494, STRIP_SECOND = 0x8e1490,
    SPRITE_RECORDS = 0x8e1478, LOCAL_VIEWS = 0x8e141c, EXTRA_VIEW = 0x8e1ecc,
    ROAD_ROWS = 0x8e14da, SHORT_TAIL_MODE = 0x8e14d2, SKY = 0x900f2c, GROUND = 0x900f30,
    SPRITE_BUFFER = 0x90224c, SPRITE_TEMPLATE = 0x91b6a0, SPRITE_COUNT = 8,
    STRIP_ORIGIN = 0x91b720, STRIP_X = 0x91b722, EXTRA_STRIP_X = 0x91b726, SAVED_HEADERS = 0x91b728,
    DISPLAY_TEMPLATE = 0x91f566, DISPLAY_TEMPLATE_BYTES = 0x240, DISPLAY_TOP = 0x91f798,
    NORMAL_TAIL = 0x91f7f6, COMPACT_TAIL = 0x91f7a6, TALL_TAIL = 0x91fa72,
};

static uint8_t *at(XtrEffectMemory m, uint32_t addr, uint32_t size)
{
    return m.memory(m.context, addr, size);
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)be16(p) << 16 | be16(p + 2);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, (uint16_t)(value >> 16));
    put16(p + 2, (uint16_t)value);
}

static uint16_t word(XtrEffectMemory m, uint32_t addr)
{
    return be16(at(m, addr, 2));
}

static uint32_t longword(XtrEffectMemory m, uint32_t addr)
{
    return be32(at(m, addr, 4));
}

static void store_word(XtrEffectMemory m, uint32_t addr, uint16_t value)
{
    put16(at(m, addr, 2), value);
}

static void store_long(XtrEffectMemory m, uint32_t addr, uint32_t value)
{
    put32(at(m, addr, 4), value);
}

static uint32_t rotate_right(uint32_t value, unsigned count)
{
    return value >> count | value << (32 - count);
}

static void copy_strip_headers(XtrEffectMemory m, unsigned views, unsigned local, uint16_t rows)
{
    const uint32_t first = longword(m, STRIP_FIRST) - 16, second = longword(m, STRIP_SECOND) - 16;
    store_word(m, SAVED_HEADERS, word(m, first));
    store_word(m, SAVED_HEADERS + 2, word(m, first + 8));
    store_word(m, SAVED_HEADERS + 4, word(m, second));
    store_word(m, SAVED_HEADERS + 6, word(m, second + 8));
    const unsigned stride = (uint16_t)(16u * rows);
    const unsigned top = *at(m, first, 1);
    const unsigned origin = word(m, STRIP_ORIGIN);
    for (unsigned i = 0; i < views; ++i) {
        const unsigned y = (uint16_t)(top + i * rows);
        const unsigned end = (uint16_t)(y + rows - 1u);
        const unsigned x = *at(m, i == local ? EXTRA_STRIP_X : STRIP_X + i, 1);
        const uint8_t column = (uint8_t)(x == 0x80 ? x : x + origin);
        for (unsigned bank = 0; bank < 2; ++bank) {
            const uint32_t base = bank ? second : first;
            uint8_t *dst = at(m, base + i * stride, 12);
            if (i) {
                const uint8_t *source = at(m, base, 12);
                memcpy(dst, source, 4);
                memcpy(dst + 8, source + 8, 4);
            }
            dst[0] = (uint8_t)y;
            dst[1] = column;
            dst[8] = (uint8_t)end;
            dst[9] = (uint8_t)((dst[9] & 0xf9u) | (y > 255u ? 4u : 0u) | (end > 255u ? 2u : 0u));
        }
    }
}

static uint32_t build_status_records(XtrEffectMemory m, uint32_t cursor, uint32_t sprite_buffer, unsigned rows,
                                     unsigned header_rows, bool compact, bool suppress_markers)
{
    store_long(m, cursor, 0x00968020);
    cursor += 4;
    uint32_t record = (sprite_buffer + 15u) & ~UINT32_C(15);
    const unsigned record_bytes = rows * 32u + 32u;
    for (unsigned i = 0; i < SPRITE_COUNT; ++i, record += record_bytes) {
        const uint8_t *sprite = at(m, SPRITE_TEMPLATE + i * 16u, 16);
        uint8_t *scratch = at(m, record, record_bytes);
        const unsigned reg = 0x120 + i * 4u;
        const bool blank = compact && i >= 3 && suppress_markers;
        const unsigned end = sprite[0] + (blank ? 1u : header_rows);
        store_long(m, cursor, (reg << 16) | (record >> 16));
        store_long(m, cursor + 4, ((reg + 2u) << 16) | (uint16_t)record);
        cursor += 8;
        memset(scratch, 0, record_bytes);
        memcpy(scratch, sprite, 4);
        memcpy(scratch + 8, sprite + 4, 4);
        scratch[8] = (uint8_t)end;
        scratch[9] = (uint8_t)((scratch[9] & 0xfdu) | (end > 255u ? 2u : 0u));
        store_long(m, SPRITE_RECORDS + 4u * (SPRITE_COUNT - 1u - i), record + 16);
        if (blank) continue;
        const uint32_t pattern[4] = {be32(sprite + 8), be32(sprite + 12),
                                    rotate_right(be32(sprite + 8), 1), rotate_right(be32(sprite + 12), 1)};
        for (unsigned row = 0; row < rows; ++row)
            for (unsigned lane = 0; lane < 4; ++lane) {
                uint8_t *p = scratch + 16 + row * 32u + lane * 8u;
                put32(p, pattern[lane]);
                put32(p + 4, pattern[lane]);
            }
    }
    return cursor;
}

bool xtr_build_display_scratch(XtrEffectMemory m, uint32_t display, uint32_t draw_bank, XtrDisplayScratch *out)
{
    const unsigned total = word(m, TOTAL_ROWS), local = word(m, LOCAL_VIEWS);
    const unsigned extra = word(m, EXTRA_VIEW);
    const bool tall = word(m, TALL) != 0, compact = (word(m, PROFILE) & 0x8000u) != 0;
    const unsigned rows = tall ? total / 2u : total;
    const unsigned views = local + extra;
    const uint16_t strip_rows = word(m, STRIP_ROWS);
    if (!rows || rows > 256 || !views || local > 4 || extra > 1 || !strip_rows) return false;
    const uint8_t top = *at(m, DISPLAY_TOP, 1);
    const uint32_t sprites = longword(m, SPRITE_BUFFER);
    const uint32_t plane_span = compact ? 0x2800u : word(m, QUARTER_WIDTH) * (uint32_t)total;
    store_long(m, PLANE_SPAN, plane_span);
    memcpy(at(m, display, DISPLAY_TEMPLATE_BYTES), at(m, DISPLAY_TEMPLATE, DISPLAY_TEMPLATE_BYTES),
           DISPLAY_TEMPLATE_BYTES);
    uint32_t cursor = build_status_records(m, display + DISPLAY_TEMPLATE_BYTES, sprites, rows,
                                          tall ? total : total * 2u, compact, !word(m, MARKER_MODE));
    copy_strip_headers(m, views, local, strip_rows);
    store_long(m, DISPLAY_PLANES, cursor);
    for (unsigned i = 0; i < 8; ++i) {
        const unsigned reg = compact ? 0xe0 + i * 4u : 0xe0 + (i / 4u) * 4u + (i % 4u) * 8u;
        uint8_t *dest = at(m, cursor, 8);
        put16(dest, (uint16_t)reg);
        put16(dest + 2, (uint16_t)(draw_bank >> 16));
        put16(dest + 4, (uint16_t)(reg + 2));
        put16(dest + 6, (uint16_t)draw_bank);
        cursor += 8;
        if (compact) draw_bank += plane_span;
    }
    store_long(m, DISPLAY_ROWS, cursor);
    const unsigned record_bytes = compact ? 20u : 24u;
    uint8_t *list = at(m, cursor, rows * 2u * record_bytes);
    uint32_t scan = UINT32_C(0x00e1fffe) | rotate_right((uint16_t)(top - 1u), 8);
    bool extend = false;
    for (unsigned i = 0; i < 2 * rows; ++i) {
        uint8_t *line = list + i * record_bytes;
        put32(line, scan);
        scan += UINT32_C(0x01000000);
        extend = scan < UINT32_C(0x01000000);
        if (!compact) {
            put32(line + 4, i & 1u ? 0x01020021 : 0x01020010);
            line += 4;
        }
        put32(line + 4, 0x01062020);
        put32(line + 8, 0x01800000);
        put32(line + 12, 0x01062220);
        put32(line + 16, 0x01800000);
    }
    cursor += 2 * rows * record_bytes;
    const bool long_view = rows > 108;
    const bool short_tail = (word(m, SHORT_TAIL_MODE) & 0x8000u) != 0;
    const uint32_t tail = long_view ? TALL_TAIL : short_tail ? COMPACT_TAIL : NORMAL_TAIL;
    const uint32_t bytes = long_view ? 20 : short_tail ? 80 : 636;
    const uint8_t *source = at(m, tail, bytes);
    memcpy(at(m, cursor, bytes), source, bytes);
    *out = (XtrDisplayScratch){
        .tail_source = tail + bytes, .tail_end = cursor + bytes, .last_word = be32(source + bytes - 4),
        .sprite_buffer = sprites, .plane_span = plane_span, .rows = (uint16_t)rows, .top = top,
        .extend = tall ? (total & 1u) != 0 : extend,
    };
    return true;
}

bool xtr_fill_gradient_scratch(XtrEffectMemory m, XtrGradientScratch *out)
{
    const unsigned height = word(m, HEIGHT), road = word(m, ROAD_ROWS);
    const unsigned scale = word(m, TALL) ? 1 : 2;
    const unsigned local = word(m, LOCAL_VIEWS), views = local + (word(m, EXTRA_VIEW) != 0);
    if (height <= road || height * scale > 256 || !views || local > 4) return false;
    const unsigned sky_rows = (height - road) * scale, road_rows = road * scale;
    const unsigned stride = word(m, PROFILE) ? 20 : 24;
    const uint32_t sky = longword(m, SKY), ground = longword(m, GROUND);
    const uint32_t dest = longword(m, DISPLAY_ROWS) + (stride == 20 ? 10u : 14u);
    const uint8_t *sky_data = at(m, sky, sky_rows * 4);
    const uint8_t *ground_data = ground && road_rows ? at(m, ground, road_rows * 4) : NULL;
    uint8_t *records = at(m, dest, (views * height * scale - 1u) * stride + 10u);
    XtrPaletteWords color = {0};
    for (unsigned i = 0; i < views; ++i) {
        for (unsigned row = 0; row < sky_rows; ++row) {
            color = xtr_split_course_rgb(be32(sky_data + (sky_rows - 1u - row) * 4u));
            uint8_t *p = records + (i * height * scale + row) * stride;
            put16(p, color.high);
            put16(p + 8, color.low);
        }
        if (ground_data) {
            for (unsigned row = 0; row < road_rows; ++row) {
                color = xtr_split_course_rgb(be32(ground_data + row * 4u));
                uint8_t *p = records + (i * height * scale + sky_rows + row) * stride;
                put16(p, color.high);
                put16(p + 8, color.low);
            }
        }
    }
    const bool skip_ground = road_rows && !ground_data;
    *out = (XtrGradientScratch){
        .end = dest + views * height * scale * stride, .sky_end = sky - 4,
        .ground_end = ground + (ground_data ? road_rows * 4u : 0),
        .row_counter = skip_ground ? road_rows * stride : ground_data ? 0xffff : 0,
        .flag_value = skip_ground ? road_rows * stride : ground_data ? color.low : 0,
        .stride = (uint16_t)stride, .last_red_high = color.high & 0xf00u, .last_red_low = color.low & 0xf00u,
        .last_color_low = color.low, .long_counter = skip_ground,
    };
    return true;
}
