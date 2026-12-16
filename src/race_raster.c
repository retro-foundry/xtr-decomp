#include "race_raster.h"
#include "chunky_frame.h"
#include "frame_memory.h"
#include "race_backdrop.h"

#include <string.h>

enum { COLOUR_TILES = 128, TILE_SIDE = 64, TEXELS_PER_TILE = TILE_SIDE * TILE_SIDE, PALETTE_MASK_WORDS = 256 / 32 };

typedef struct {
    const uint8_t *source;
    uint32_t used[PALETTE_MASK_WORDS];
    bool valid, gradient, transposed;
} ColourTile;

#if defined(__amigaos__) && defined(__GNUC__) && defined(__mc68060__)
#define XTR_HAVE_ROAD_ATLAS 1

enum { ATLAS_SLOTS = 32, ATLAS_TILES = 4, ATLAS_SIDE = ATLAS_TILES * TILE_SIDE };

typedef struct {
    const uint8_t *tile[ATLAS_TILES][2 * ATLAS_TILES];
    uint32_t used[PALETTE_MASK_WORDS];
    XtrRoadGridTexture grid;
    void *context;
    int32_t x, z;
    unsigned frame;
    bool assigned, transpose, ready;
} AtlasPatch;
#endif

struct XtrRoadColourCache {
#ifdef XTR_HAVE_ROAD_ATLAS
    uint32_t *atlas;
    AtlasPatch patches[ATLAS_SLOTS];
    unsigned frame, last_slot;
    bool atlas_attempted, atlas_wide;
#endif
    const uint8_t *last_tile, *last_rgb;
    bool last_transposed;
    ColourTile tiles[COLOUR_TILES];
    uint32_t palette[256];
    _Alignas(XTR_CACHE_LINE) uint32_t pixels[COLOUR_TILES][TEXELS_PER_TILE];
    uint32_t (*columns)[TEXELS_PER_TILE];
};

void xtr_road_reset_colours(XtrRoadColourCache *cache)
{
    if (cache) {
#ifdef XTR_HAVE_ROAD_ATLAS
        xtr_frame_free(cache->atlas);
        cache->atlas = NULL;
        cache->atlas_attempted = false;
        cache->atlas_wide = false;
        cache->frame = 0;
        memset(cache->patches, 0, sizeof cache->patches);
#endif
        cache->last_tile = NULL;
        memset(cache->tiles, 0, sizeof cache->tiles);
    }
}

void xtr_road_free_colours(XtrRoadColourCache *cache)
{
    if (cache) {
#ifdef XTR_HAVE_ROAD_ATLAS
        xtr_frame_free(cache->atlas);
#endif
        xtr_frame_free(cache->columns);
        xtr_frame_free(cache);
    }
}

bool xtr_road_prepare_colours(XtrRoadColourCache **cache, const uint32_t palette[256])
{
    if (!*cache) {
        *cache = xtr_frame_alloc(sizeof **cache);
        if (!*cache) return false;
        (*cache)->columns = NULL;
#ifdef XTR_HAVE_ROAD_ATLAS
        (*cache)->atlas = NULL;
#endif
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
        (*cache)->columns = xtr_frame_alloc(sizeof (*cache)->pixels);
#endif
        xtr_road_reset_colours(*cache);
        memcpy((*cache)->palette, palette, sizeof (*cache)->palette);
    }
    XtrRoadColourCache *c = *cache;
#ifdef XTR_HAVE_ROAD_ATLAS
    if (!c->atlas_attempted) {
        c->atlas = xtr_frame_alloc(sizeof *c->atlas * ATLAS_SLOTS * ATLAS_SIDE * ATLAS_SIDE);
        c->atlas_attempted = true;
    }
    if (++c->frame == 0) {
        memset(c->patches, 0, sizeof c->patches);
        ++c->frame;
    }
#endif
    if (!memcmp(c->palette, palette, sizeof c->palette)) return true;
    c->last_tile = NULL;
    uint32_t changed[PALETTE_MASK_WORDS] = {0};
    for (unsigned i = 0; i < 256; ++i)
        if (palette[i] != c->palette[i]) changed[i / 32] |= UINT32_C(1) << (i % 32);
#ifdef XTR_HAVE_ROAD_ATLAS
    for (unsigned i = 0; i < ATLAS_SLOTS; ++i) {
        AtlasPatch *patch = &c->patches[i];
        if (!patch->ready) continue;
        for (unsigned j = 0; j < PALETTE_MASK_WORDS; ++j)
            if (patch->used[j] & changed[j]) {
                patch->ready = false;
                break;
            }
    }
#endif
    for (unsigned i = 0; i < COLOUR_TILES; ++i) {
        ColourTile *tile = &c->tiles[i];
        if (!tile->valid || tile->gradient) continue;
        for (unsigned j = 0; j < PALETTE_MASK_WORDS; ++j) {
            if (tile->used[j] & changed[j]) {
                tile->valid = false;
                tile->transposed = false;
                break;
            }
        }
    }
    memcpy(c->palette, palette, sizeof c->palette);
    return true;
}

#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
static void bake_tile(uint32_t *output, const uint8_t *source, const uint32_t *palette, uint8_t *seen)
{
    /* Mark the indices while expanding the tile. Packing the flags once
       per palette entry avoids a variable shift and a mask read/write
       for every texel. */
    unsigned groups = TEXELS_PER_TILE / 4, index;
#define BAKE_PIXEL \
        "move.b (%[source]),%[index]\n\t" \
        "move.b #1,(%[seen],%[index].w)\n\t" \
        "move.l (%[palette],%[index].w*4),(%[output])+\n\t" \
        "addq.l #4,%[source]\n\t"
    __asm__ volatile (
        "moveq #0,%[index]\n"
        "1:\n\t"
        BAKE_PIXEL BAKE_PIXEL BAKE_PIXEL BAKE_PIXEL
        "subq.l #1,%[groups]\n\t"
        "bne.s 1b"
        : [output] "+&a" (output), [source] "+&a" (source),
          [groups] "+&d" (groups), [index] "=&d" (index)
        : [palette] "a" (palette), [seen] "a" (seen)
        : "cc", "memory");
#undef BAKE_PIXEL
}

static const uint8_t *colour_tile(XtrRoadColourCache *cache, const uint8_t *source, bool transpose)
{
    if (cache->last_tile == source && cache->last_transposed == transpose) return cache->last_rgb;
    /* Chk tiles have four byte lanes, which can have different sampling
       addresses. Probe on the complete address so lanes remain distinct. */
    unsigned slot = ((uintptr_t)source >> 14) & (COLOUR_TILES - 1);
    for (unsigned probes = 0; probes < COLOUR_TILES; ++probes, slot = (slot + 1) & (COLOUR_TILES - 1)) {
        ColourTile *tile = &cache->tiles[slot];
        uint32_t *pixels = cache->pixels[slot];
        if (!tile->source) {
            tile->source = source;
            uint8_t seen[256] = {0};
            bake_tile(pixels, source, cache->palette, seen);
            for (unsigned i = 0; i < 256; ++i)
                if (seen[i]) tile->used[i / 32] |= UINT32_C(1) << (i % 32);
            tile->gradient = seen[XTR_SKY_INDEX] != 0;
            tile->valid = true;
        }
        if (tile->source != source) continue;
        /* Gradient entries depend on the output row. The span samples
           those tiles against its current palette. */
        cache->last_tile = source;
        cache->last_transposed = transpose;
#ifdef XTR_HAVE_ROAD_ATLAS
        cache->last_slot = slot;
#endif
        cache->last_rgb = NULL;
        if (tile->gradient) return NULL;
        if (!tile->valid) {
            for (unsigned i = 0; i < TEXELS_PER_TILE; ++i) pixels[i] = cache->palette[source[i * 4]];
            tile->valid = true;
        }
        if (transpose) {
            uint32_t *column = cache->columns[slot];
            if (!tile->transposed) {
                /* Reuse each source cache line across four columns. */
                for (unsigned x = 0; x < TILE_SIDE; x += 4, column += 4 * TILE_SIDE) {
                    for (unsigned z = 0; z < TILE_SIDE; ++z) {
                        const uint32_t *row = pixels + z * TILE_SIDE + x;
                        column[z] = row[0];
                        column[z + TILE_SIDE] = row[1];
                        column[z + 2 * TILE_SIDE] = row[2];
                        column[z + 3 * TILE_SIDE] = row[3];
                    }
                }
                tile->transposed = true;
            }
            pixels = cache->columns[slot];
        }
        cache->last_rgb = (const uint8_t *)pixels;
        return cache->last_rgb;
    }
    return NULL;
}
#endif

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
                                   uint32_t x, uint32_t z, int32_t dx, int32_t dz, bool rgb, unsigned stride)
{
    uint16_t x_phase = dx < 0 ? (uint16_t)~x : (uint16_t)x;
    uint16_t z_phase = dz < 0 ? (uint16_t)~z : (uint16_t)z;
    const unsigned x_step = dx < 0 ? (unsigned)-dx : (unsigned)dx;
    const unsigned z_step = dz < 0 ? (unsigned)-dz : (unsigned)dz;
    const unsigned x_advance = x_step >> 16;
    const int z_stride = dz < 0 ? -(int)stride : (int)stride;
    unsigned column = x >> 16;
    const uint8_t *row = texels + (z >> 16) * stride;
#define DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        "move." MOVE " (%[row],%[column].w*4),(%[output])+\n\t" \
        "add.w %[x_step],%[x_phase]\n\t" \
        COLUMN_OP ".w %[x_advance],%[column]\n\t" \
        ROW_STEP

#define DRAW_CARRY_ROW_STEP \
        "add.w %[z_step],%[z_phase]\n\t" \
        "bcc.s 2f\n\t" \
        "adda.l %[z_stride],%[row]\n" \
        "2:\n\t"
    /* Peel the one- and two-pixel tails before the four-pixel loop. */
#define DRAW_CARRY_LOOP(MOVE, COLUMN_OP, ROW_STEP) \
    __asm__ volatile ( \
        "lsr.l #1,%[count]\n\t" \
        "bcc.s 1f\n\t" \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        "1:\n\t" \
        "lsr.l #1,%[count]\n\t" \
        "bcc.s 3f\n\t" \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        "3:\n\t" \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        DRAW_CARRY_PIXEL(MOVE, COLUMN_OP, ROW_STEP) \
        "subq.l #1,%[count]\n\t" \
        "bne.s 3b"

#define DRAW_CARRY(MOVE, COLUMN_OP) \
    DRAW_CARRY_LOOP(MOVE, COLUMN_OP, DRAW_CARRY_ROW_STEP) \
        : [column] "+&d" (column), [row] "+&a" (row), [output] "+&a" (output), \
          [count] "+&d" (count), [x_phase] "+&d" (x_phase), [z_phase] "+&d" (z_phase) \
        : [x_step] "d" (x_step), [z_step] "d" (z_step), \
          [x_advance] "d" (x_advance), [z_stride] "a" (z_stride) \
        : "cc", "memory")
#define DRAW_CARRY_FIXED(MOVE, COLUMN_OP) \
    DRAW_CARRY_LOOP(MOVE, COLUMN_OP, "") \
        : [column] "+&d" (column), [output] "+&a" (output), [count] "+&d" (count), \
          [x_phase] "+&d" (x_phase) \
        : [x_step] "d" (x_step), [x_advance] "d" (x_advance), [row] "a" (row) \
        : "cc", "memory")
    /* The whole span may fit before the next row boundary. */
#define DRAW_SPAN(MOVE) \
    do { \
        if (z_phase + (count - 1u) * z_step < 65536u) { \
            if (dx < 0) DRAW_CARRY_FIXED(MOVE, "subx"); \
            else DRAW_CARRY_FIXED(MOVE, "addx"); \
        } else if (dx < 0) DRAW_CARRY(MOVE, "subx"); \
        else DRAW_CARRY(MOVE, "addx"); \
    } while (0)
    if (rgb) DRAW_SPAN("l");
    else DRAW_SPAN("b");
#undef DRAW_SPAN
#undef DRAW_CARRY_FIXED
#undef DRAW_CARRY
#undef DRAW_CARRY_LOOP
#undef DRAW_CARRY_ROW_STEP
#undef DRAW_CARRY_PIXEL
}

#ifdef XTR_HAVE_ROAD_ATLAS
static const uint8_t *atlas_patch(XtrRoadColourCache *cache, XtrRoadGridTexture grid, void *context,
                                  int32_t tx, int32_t tz, bool transpose)
{
    const bool wide = cache->atlas_wide;
    const unsigned tiles_x = (wide && !transpose) ? 2 * ATLAS_TILES : ATLAS_TILES;
    const unsigned tiles_z = (wide && transpose) ? 2 * ATLAS_TILES : ATLAS_TILES;
    const unsigned pitch = wide ? 2 * ATLAS_SIDE : ATLAS_SIDE;
    const uint32_t key = (uint32_t)(tx >> (wide && !transpose ? 3 : 2)) * 31u +
                         (uint32_t)(tz >> (wide && transpose ? 3 : 2)) * 19u;
    const unsigned slot = (key ^ (key >> 4) ^ (transpose ? 7u : 0u)) & ((ATLAS_SLOTS >> wide) - 1);
    AtlasPatch *p = &cache->patches[slot];
    uint32_t *pixels = cache->atlas + (slot << wide) * ATLAS_SIDE * ATLAS_SIDE;
    const bool same = p->assigned && p->x == tx && p->z == tz && p->transpose == transpose;
    if (same && p->frame == cache->frame && p->grid == grid && p->context == context)
        return p->ready ? (const uint8_t *)pixels : NULL;
    p->grid = grid;
    p->context = context;
    if (!same || !p->ready) memset(p->used, 0, sizeof p->used);
    p->frame = cache->frame;
    p->assigned = true;
    p->x = tx;
    p->z = tz;
    p->transpose = transpose;
    for (unsigned z = 0; z < tiles_z; ++z) {
        for (unsigned x = 0; x < tiles_x; ++x) {
            const unsigned row = transpose ? x : z, column = transpose ? z : x;
            const uint8_t *tile = grid(context, tx + (int32_t)x, tz + (int32_t)z);
            if (same && p->ready && p->tile[row][column] == tile) continue;
            const uint8_t *rgb = tile ? colour_tile(cache, tile, transpose) : NULL;
            if (!rgb) {
                p->ready = false;
                return NULL;
            }
            p->tile[row][column] = tile;
            for (unsigned j = 0; j < PALETTE_MASK_WORDS; ++j)
                p->used[j] |= cache->tiles[cache->last_slot].used[j];
            uint32_t *out = pixels + (row * pitch + column) * TILE_SIDE;
            /* Both rows are aligned in Fast RAM. Copy one texture row
               and advance to its place in the wider atlas. */
            unsigned remaining = TILE_SIDE;
            __asm__ volatile (
                "1:\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "move16 (%[src])+,(%[dst])+\n\t"
                "adda.w %[row_skip],%[dst]\n\t"
                "subq.l #1,%[remaining]\n\t"
                "bne.s 1b"
                : [dst] "+&a" (out), [src] "+&a" (rgb), [remaining] "+&d" (remaining)
                : [row_skip] "d" ((pitch - TILE_SIDE) * sizeof *out)
                : "cc", "memory");
        }
    }
    p->ready = true;
    return (const uint8_t *)pixels;
}

static unsigned draw_atlas_span(XtrRoadColourCache *cache, XtrRoadGridTexture grid, void *context,
                                int32_t *tx, int32_t *tz, int32_t *x, int32_t *z, uint8_t *output,
                                unsigned remaining, int32_t dx, int32_t dz, bool transpose)
{
    if (remaining < TILE_SIDE) return 0;
    const bool wide = cache->atlas_wide;
    const unsigned atlas_width = (wide && !transpose) ? 2 * ATLAS_TILES : ATLAS_TILES;
    const unsigned atlas_height = (wide && transpose) ? 2 * ATLAS_TILES : ATLAS_TILES;
    const uint32_t limit_x = atlas_width << 22, limit_z = atlas_height << 22;
    const int32_t bx = *tx & -(int32_t)atlas_width, bz = *tz & -(int32_t)atlas_height;
    const uint32_t px = ((uint32_t)(*tx - bx) << 22) + ((uint32_t)*x >> 2);
    const uint32_t pz = ((uint32_t)(*tz - bz) << 22) + (uint32_t)*z;
    /* Reject short spans before dividing at either atlas edge. */
    if (px + (TILE_SIDE - 1u) * (uint32_t)dx >= limit_x ||
        pz + (TILE_SIDE - 1u) * (uint32_t)dz >= limit_z) return 0;
    uint32_t count = remaining;
    if (px + (count - 1u) * (uint32_t)dx >= limit_x) count = in_tile(px, dx, limit_x - 1);
    if (pz + (count - 1u) * (uint32_t)dz >= limit_z) count = in_tile(pz, dz, limit_z - 1);
    const uint32_t end_x = px + (count - 1u) * (uint32_t)dx, end_z = pz + (count - 1u) * (uint32_t)dz;
    if (((end_x ^ px) | (end_z ^ pz)) < (1u << 22)) return 0;
    const uint8_t *rgb = atlas_patch(cache, grid, context, bx, bz, transpose);
    if (!rgb) return 0;
    if (transpose) draw_carry_span(output, rgb, count, pz, px, dz, dx, true, (ATLAS_SIDE * 4) << wide);
    else draw_carry_span(output, rgb, count, px, pz, dx, dz, true, (ATLAS_SIDE * 4) << wide);
    const int32_t next_x = (int32_t)px + (int32_t)count * dx, next_z = (int32_t)pz + (int32_t)count * dz;
    *tx = bx + (next_x >> 22);
    *tz = bz + (next_z >> 22);
    *x = (next_x & 0x3fffff) << 2;
    *z = next_z & 0x3fffff;
    return count;
}

#endif

/* Sample within one tile with eight extra fraction bits. Shift Z once per
   span so that the texture row and column can share one index word. */
static inline void draw_sampled_span(uint8_t *output, const uint8_t *texels, unsigned count,
                                     int32_t *x, int32_t *z, int32_t dx, int32_t dz, bool rgb)
{
    const int32_t dx_texel = dx / 4;
    if (dz > -65536 && dz < 65536 && count >= 8) {
        draw_carry_span(output, texels, count, (uint32_t)*x >> 2, (uint32_t)*z, dx_texel, dz, rgb, 256);
        *x += (int32_t)count * dx;
        *z += (int32_t)count * dz;
        return;
    }
    uint32_t column = (uint32_t)*x, row = (uint32_t)*z << 8;
    uint32_t xbits, index;
    const uint32_t row_step = (uint32_t)dz << 8;
#define DRAW_SAMPLED(MOVE) \
    __asm__ volatile (\
        "1:\n\t"\
        "move.l %[column],%[xbits]\n\t"\
        "move.l %[row],%[index]\n\t"\
        "swap %[xbits]\n\t"\
        "swap %[index]\n\t"\
        "move.b %[xbits],%[index]\n\t"\
        "and.w #0x3ffc,%[index]\n\t"\
        "move." MOVE " (%[texels],%[index].w),(%[output])+\n\t"\
        "add.l %[dx],%[column]\n\t"\
        "add.l %[row_step],%[row]\n\t"\
        "subq.l #1,%[count]\n\t"\
        "bne.s 1b"\
        : [column] "+&d" (column), [row] "+&d" (row), [output] "+&a" (output),\
          [count] "+&d" (count), [xbits] "=&d" (xbits), [index] "=&d" (index)\
        : [texels] "a" (texels), [dx] "d" (dx), [row_step] "d" (row_step)\
        : "cc", "memory")
    if (rgb) DRAW_SAMPLED("l");
    else DRAW_SAMPLED("b");
#undef DRAW_SAMPLED
    *x = (int32_t)column;
    *z = (int32_t)row >> 8;
}

#endif

static bool draw_grid_jumps(XtrRoadLine line, uint16_t width, uint8_t *output,
                             XtrRoadGridTexture texture, void *context,
                             int32_t step_x, int32_t step_z, int32_t limit_x, int32_t limit_z,
                             const uint32_t *colours)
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
        if (colours) ((uint32_t *)output)[i] = colours[texels[offset]];
        else output[i] = texels[offset];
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
                      XtrRoadTexture texture, XtrRoadGridTexture grid, void *context,
                      XtrRoadColourCache *cache, const uint32_t *colours)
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
               draw_grid_jumps(line, width, output, grid, context, step_x, -view_step, limit_x, limit_z, colours);
    const int32_t step_z = -view_step;
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    const int32_t dx = step_x / 4;
    /* Use the slower-moving axis for the row carry. The colour cache
       keeps both layouts so that steering can change the choice. */
    const bool transpose = cache && cache->columns && dx > -65536 && dx < 65536 &&
                           (dx < 0 ? -dx : dx) < (step_z < 0 ? -step_z : step_z);
#ifdef XTR_HAVE_ROAD_ATLAS
    const bool atlas = cache && cache->atlas && fraction == 8 && !order && grid && width <= 2048 &&
                       dx >= -262144 && dx <= 262144 && step_z >= -262144 && step_z <= 262144 &&
                       (transpose || (step_z > -65536 && step_z < 65536));
    const bool use_wide = width == XTR_CHUNKY_WIDTH;
    if (atlas && cache->atlas_wide != use_wide) {
        memset(cache->patches, 0, sizeof cache->patches);
        cache->atlas_wide = use_wide;
    }
    const int mask_x = -(use_wide && !transpose ? 2 * ATLAS_TILES : ATLAS_TILES);
    const int mask_z = -(use_wide && transpose ? 2 * ATLAS_TILES : ATLAS_TILES);
    int32_t attempted_x = INT32_MIN, attempted_z = INT32_MIN;
#endif
#endif
    int32_t x = (int32_t)line.local_x, z = (int32_t)line.local_z;
    int32_t tile = signed_word(line.tile_slot), tx = line.tile_x, tz = line.tile_z;
    for (unsigned pixel = 0; pixel < width;) {
#ifdef XTR_HAVE_ROAD_ATLAS
        if (atlas && ((tx & mask_x) != attempted_x || (tz & mask_z) != attempted_z)) {
            attempted_x = tx & mask_x;
            attempted_z = tz & mask_z;
            const unsigned covered = draw_atlas_span(cache, grid, context, &tx, &tz, &x, &z,
                                                     output + 4 * pixel, width - pixel, dx, step_z, transpose);
            if (covered) {
                pixel += covered;
                continue;
            }
        }
#endif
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
            const uint8_t *rgb = cache && count >= 8 ? colour_tile(cache, texels, transpose) : NULL;
            if (rgb && transpose) {
                draw_carry_span(output + 4 * pixel, rgb, count, (uint32_t)z, (uint32_t)x >> 2, step_z, dx, true, 256);
                x += (int32_t)count * step_x;
                z += (int32_t)count * step_z;
                pixel = stop;
            } else if (rgb || !colours) {
                draw_sampled_span(output + (rgb ? 4 * pixel : pixel), rgb ? rgb : texels,
                                  count, &x, &z, step_x, step_z, rgb != NULL);
                pixel = stop;
            }
        }
#else
        (void)cache;
#endif
        for (; pixel < stop; ++pixel) {
            const unsigned offset = (((unsigned)z >> fraction) & 0x3f00u) | (((unsigned)x >> (8 + fraction)) & 0xfcu);
            if (colours) ((uint32_t *)output)[pixel] = colours[texels[offset]];
            else output[order ? order[pixel] : pixel] = texels[offset];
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
    return draw_line(line, width, order, output, texture, NULL, context, NULL, NULL);
}

bool xtr_road_draw_linear(XtrRoadLine line, uint16_t width, uint8_t *output,
                          XtrRoadGridTexture texture, void *context)
{
    return draw_line(line, width, NULL, output, NULL, texture, context, NULL, NULL);
}

bool xtr_road_draw_rgb(XtrRoadLine line, uint16_t width, uint32_t *output, XtrRoadGridTexture texture,
                       void *context, XtrRoadColourCache *cache, const uint32_t palette[256])
{
    return draw_line(line, width, NULL, (uint8_t *)output, NULL, texture, context, cache, palette);
}
