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

#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
/* The word adds accumulate the fractional steps. Apply the X carry with
   the whole-texel step and move the row address only when Z rolls over. */
static inline void draw_carry_span(uint8_t *output, const uint8_t *texels, unsigned count,
                                   uint32_t x, uint32_t z, int32_t dx, int32_t dz)
{
    uint16_t x_phase = dx < 0 ? (uint16_t)~x : (uint16_t)x;
    uint16_t z_phase = dz < 0 ? (uint16_t)~z : (uint16_t)z;
    const unsigned x_step = dx < 0 ? (unsigned)-dx : (unsigned)dx;
    const unsigned z_step = dz < 0 ? (unsigned)-dz : (unsigned)dz;
    const unsigned x_advance = x_step >> 16;
    const int z_stride = dz < 0 ? -256 : 256;
    unsigned column = x >> 16;
    const uint8_t *row = texels + (z >> 16) * 256;
#define DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        "move.b (%[row],%[column].w*4),(%[output])+\n\t" \
        "add.w %[x_step],%[x_phase]\n\t" \
        COLUMN_OP ".w %[x_advance],%[column]\n\t" \
        ROW_STEP

#define DRAW_CARRY_ROW_STEP \
        "add.w %[z_step],%[z_phase]\n\t" \
        "bcc.s 2f\n\t" \
        "adda.l %[z_stride],%[row]\n" \
        "2:\n\t"
    /* Peel the one- and two-pixel tails before the four-pixel loop. */
#define DRAW_CARRY_LOOP(COLUMN_OP, ROW_STEP) \
    __asm__ volatile ( \
        "lsr.l #1,%[count]\n\t" \
        "bcc.s 1f\n\t" \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        "1:\n\t" \
        "lsr.l #1,%[count]\n\t" \
        "bcc.s 3f\n\t" \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        "3:\n\t" \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(COLUMN_OP, ROW_STEP) \
        "subq.l #1,%[count]\n\t" \
        "bne.s 3b"

#define DRAW_CARRY(COLUMN_OP) \
    DRAW_CARRY_LOOP(COLUMN_OP, DRAW_CARRY_ROW_STEP) \
        : [column] "+&d" (column), [row] "+&a" (row), [output] "+&a" (output), \
          [count] "+&d" (count), [x_phase] "+&d" (x_phase), [z_phase] "+&d" (z_phase) \
        : [x_step] "d" (x_step), [z_step] "d" (z_step), \
          [x_advance] "d" (x_advance), [z_stride] "a" (z_stride) \
        : "cc", "memory")
#define DRAW_CARRY_FIXED(COLUMN_OP) \
    DRAW_CARRY_LOOP(COLUMN_OP, "") \
        : [column] "+&d" (column), [output] "+&a" (output), [count] "+&d" (count), \
          [x_phase] "+&d" (x_phase) \
        : [x_step] "d" (x_step), [x_advance] "d" (x_advance), [row] "a" (row) \
        : "cc", "memory")
    /* The whole span may fit before the next row boundary. */
    if (z_phase + (count - 1u) * z_step < 65536u) {
        if (dx < 0) DRAW_CARRY_FIXED("subx");
        else DRAW_CARRY_FIXED("addx");
    } else if (dx < 0) DRAW_CARRY("subx");
    else DRAW_CARRY("addx");
#undef DRAW_CARRY_FIXED
#undef DRAW_CARRY
#undef DRAW_CARRY_LOOP
#undef DRAW_CARRY_ROW_STEP
#undef DRAW_CARRY_PIXEL
}

/* Sample within one tile with eight extra fraction bits. Shift Z once per
   span so that the texture row and column can share one index word. */
static inline void draw_sampled_span(uint8_t *output, const uint8_t *texels, unsigned count,
                                     int32_t *x, int32_t *z, int32_t dx, int32_t dz)
{
    const int32_t dx_texel = dx / 4;
    if (dz > -65536 && dz < 65536 && count >= 8) {
        draw_carry_span(output, texels, count, (uint32_t)*x >> 2, (uint32_t)*z, dx_texel, dz);
        *x += (int32_t)count * dx;
        *z += (int32_t)count * dz;
        return;
    }
    uint32_t column = (uint32_t)*x, row = (uint32_t)*z << 8;
    uint32_t xbits, index;
    const uint32_t row_step = (uint32_t)dz << 8;
    __asm__ volatile (
        "1:\n\t"
        "move.l %[column],%[xbits]\n\t"
        "move.l %[row],%[index]\n\t"
        "swap %[xbits]\n\t"
        "swap %[index]\n\t"
        "move.b %[xbits],%[index]\n\t"
        "and.w #0x3ffc,%[index]\n\t"
        "move.b (%[texels],%[index].w),(%[output])+\n\t"
        "add.l %[dx],%[column]\n\t"
        "add.l %[row_step],%[row]\n\t"
        "subq.l #1,%[count]\n\t"
        "bne.s 1b"
        : [column] "+&d" (column), [row] "+&d" (row), [output] "+&a" (output),
          [count] "+&d" (count), [xbits] "=&d" (xbits), [index] "=&d" (index)
        : [texels] "a" (texels), [dx] "d" (dx), [row_step] "d" (row_step)
        : "cc", "memory");
    *x = (int32_t)column;
    *z = (int32_t)row >> 8;
}

#endif

static bool draw_grid_jumps(XtrRoadLine line, uint16_t width, uint8_t *output,
                             XtrRoadGridTexture texture, void *context,
                             int32_t step_x, int32_t step_z, int32_t limit_x, int32_t limit_z)
{
    /* Near the horizon a pixel may skip entire tiles. Split each step
       once so the inner loop still wraps only its local remainder. */
    const int32_t tiles_x = step_x / limit_x, tiles_z = step_z / limit_z;
    step_x %= limit_x;
    step_z %= limit_z;
    int32_t x = (int32_t)line.local_x, z = (int32_t)line.local_z, tx = line.tile_x, tz = line.tile_z;
    const unsigned fraction = line.extra_fraction;
    for (unsigned i = 0; i < width; ++i) {
        const uint8_t *texels = texture(context, tx, tz);
        if (!texels) return false;
        const unsigned offset = (((unsigned)z >> fraction) & 0x3f00u) | (((unsigned)x >> (8 + fraction)) & 0xfcu);
        output[i] = texels[offset];
        tx += tiles_x;
        tz += tiles_z;
        x += step_x;
        z += step_z;
        if (x < 0) { --tx; x += limit_x; }
        if (x >= limit_x) { ++tx; x -= limit_x; }
        if (z < 0) { --tz; z += limit_z; }
        if (z >= limit_z) { ++tz; z -= limit_z; }
    }
    return true;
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
    if (view_step < -limit_z || view_step > limit_z || step_x < -limit_x || step_x > limit_x)
        return grid && view_step != INT32_MIN &&
               draw_grid_jumps(line, width, output, grid, context, step_x, -view_step, limit_x, limit_z);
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
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
        if (!order && fraction == 8 && count) {
            draw_sampled_span(output + pixel, texels, count, &x, &z, step_x, step_z);
            pixel = stop;
        } else
#endif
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
