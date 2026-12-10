#include "race_raster.h"

#include <stddef.h>

unsigned xtr_road_pair_gap(uint32_t walker)
{
    switch (walker) {
    case 0x9102eau: case 0x91066eu: case 0x910a0au: case 0x910dbeu: return 2;
    case 0x9101c6u: case 0x910556u: case 0x9108d8u: case 0x910c9eu: return 4;
    case 0x91040au: case 0x91077eu: case 0x910b3au: case 0x910edeu: return 8;
    default: return 0;
    }
}

static uint32_t read_step(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool xtr_road_column_order(uint16_t width, unsigned gap, const uint8_t *pair_steps, uint16_t *order)
{
    uint32_t column = 0;
    for (unsigned x = 0; x < width; ++x) {
        const uint32_t at = column + ((x & 1u) ? gap : 0);
        if (at >= width) return false;
        order[x] = (uint16_t)at;
        if (x & 1u) {
            column += read_step(pair_steps);
            pair_steps += 4;
        }
    }
    return true;
}

static int32_t signed_word(uint16_t word)
{
    return word & 0x8000u ? (int32_t)word - 65536 : word;
}

static int32_t signed_long(uint32_t value)
{
    return (int32_t)((value & UINT32_C(0x80000000)) ? (int64_t)value - INT64_C(0x100000000) : value);
}

static uint32_t in_tile(int32_t fraction, int32_t step, int32_t last)
{
    if (step > 0) return (uint32_t)((last - fraction) / step) + 1u;
    if (step < 0) return (uint32_t)(fraction / -step) + 1u;
    return UINT32_MAX;
}

static bool draw_line(XtrRoadLine line, uint16_t width, const uint16_t *order, uint8_t *output,
                      XtrRoadTexture texture, XtrRoadGridTexture grid, void *context)
{
    /* X uses two extra fraction bits to address four-byte texture entries.
     * The scan walks against the X component of the view vector in Z. */
    const unsigned fraction = line.extra_fraction;
    if (fraction > 8) return false;
    const int32_t limit_x = 65536 << fraction, limit_z = 16384 << fraction;
    const int32_t step_x = fraction ? signed_long(line.step_z << 2) : signed_word((uint16_t)(line.step_z << 2));
    const int32_t view_step = signed_long(line.step_x);
    if (view_step < -limit_z || view_step > limit_z || step_x < -limit_x || step_x > limit_x) return false;
    const int32_t step_z = -view_step;
    int32_t x = (int32_t)line.local_x, z = (int32_t)line.local_z;
    int32_t tile = signed_word(line.tile_slot), tx = line.tile_x, tz = line.tile_z;
    for (unsigned pixel = 0; pixel < width;) {
        const uint8_t *texels = grid ? grid(context, tx, tz) : texture(context, tile);
        if (!texels) return false;
        const uint32_t across_x = in_tile(x, step_x, limit_x - 4);
        const uint32_t across_z = in_tile(z, step_z, limit_z - 1);
        uint32_t count = width - pixel;
        if (count > across_x) count = across_x;
        if (count > across_z) count = across_z;
        const unsigned stop = pixel + count;
        for (; pixel < stop; ++pixel) {
            const unsigned offset = (((unsigned)z >> fraction) & 0x3f00u) | (((unsigned)x >> (8 + fraction)) & 0xfcu);
            output[order ? order[pixel] : pixel] = texels[offset];
            x += step_x;
            z += step_z;
        }
        if (x < 0) { --tile; --tx; x += limit_x; }
        if (x >= limit_x) { ++tile; ++tx; x -= limit_x; }
        if (z < 0) { tile -= 128; --tz; z += limit_z; }
        if (z >= limit_z) { tile += 128; ++tz; z -= limit_z; }
    }
    return true;
}

bool xtr_road_draw_line(XtrRoadLine line, uint16_t width, const uint16_t *order,
                        uint8_t *output, XtrRoadTexture texture, void *context)
{
    return draw_line(line, width, order, output, texture, NULL, context);
}

bool xtr_road_draw_linear(XtrRoadLine line, uint16_t width, uint8_t *output,
                          XtrRoadGridTexture texture, void *context)
{
    return draw_line(line, width, NULL, output, NULL, texture, context);
}
