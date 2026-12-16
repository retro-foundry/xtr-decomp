#include "race_raster.h"
#include "race_backdrop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t origin[0x4000], after[0x4000], before[0x4000];

typedef struct { unsigned reads; int32_t tile[2]; } Visit;

static const uint8_t *texture(void *context, int32_t tile)
{
    Visit *visit = context;
    if (visit->reads >= 2) return NULL;
    visit->tile[visit->reads++] = tile;
    if (tile == -129) return before;
    if (tile == 129) return after;
    if (!tile) return origin;
    return NULL;
}

static const uint8_t *grid(void *context, int32_t x, int32_t z)
{
    Visit *visit = context;
    if (visit->reads++ == 0 && x == 127 && z == 4) return origin;
    if (visit->reads == 2 && x == 128 && z == 5) return after;
    return NULL;
}

static const uint8_t *jump_grid(void *context, int32_t x, int32_t z)
{
    Visit *visit = context;
    if (visit->reads++ == 0 && x == 127 && z == 2) return origin;
    if (visit->reads == 2 && x == 130 && z == -2) return after;
    return NULL;
}

static const uint8_t *reverse_grid(void *context, int32_t x, int32_t z)
{
    Visit *visit = context;
    if (visit->reads++ == 0 && x == 128 && z == 5) return origin;
    if (visit->reads == 2 && x == 127 && z == 4) return before;
    return NULL;
}

static const uint8_t *single_tile(void *context, int32_t x, int32_t z)
{
    return !x && !z ? context : NULL;
}

typedef struct { const uint8_t *second; bool vertical; } AtlasTiles;

static const uint8_t *atlas_grid(void *context, int32_t x, int32_t z)
{
    const AtlasTiles *tiles = context;
    return (tiles->vertical ? z : x) == 1 ? tiles->second : origin;
}

static void expect(bool passed, const char *label)
{
    if (!passed) {
        fprintf(stderr, "road raster %s differs\n", label);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    static const uint8_t steps[] = {0, 0, 0, 1, 0, 0, 0, 0};
    static const uint16_t expected_order[] = {0, 2, 1, 3};
    uint16_t order[4];
    expect(xtr_road_pair_gap(0x9102ea) == 2 && xtr_road_pair_gap(0x910c9e) == 4 &&
           xtr_road_pair_gap(0x91077e) == 8 && !xtr_road_pair_gap(0), "layout selectors");
    expect(xtr_road_column_order(4, 2, steps, order) &&
           !memcmp(order, expected_order, sizeof order), "lane order");
    static const uint8_t grouped_steps[] = {
        0,0,0,8, 255,255,255,249, 0,0,0,8, 255,255,255,249,
        0,0,0,8, 255,255,255,249, 0,0,0,8, 0,0,0,5
    };
    static const uint16_t grouped_order[] = {0,4,8,12,1,5,9,13,2,6,10,14,3,7,11,15};
    uint16_t grouped[16];
    expect(xtr_road_column_order(16, 4, grouped_steps, grouped) &&
           !memcmp(grouped, grouped_order, sizeof grouped), "signed pair steps");

    origin[0] = 9;
    origin[0x3ffc] = 11;
    after[0] = 22;
    before[0x3ffc] = 24;
    uint8_t output[4];
    Visit visit = {0};
    const XtrRoadLine rising = {.step_x = (uint32_t)-2, .step_z = 2,
                                  .local_x = 65528, .local_z = 16382};
    expect(xtr_road_draw_line(rising, 4, order, output, texture, &visit) &&
           !memcmp(output, (uint8_t[]){11,22,22,22}, sizeof output) &&
           visit.reads == 2 && visit.tile[0] == 0 && visit.tile[1] == 129, "forward corner");

    visit = (Visit){0};
    const XtrRoadLine falling = {.step_x = 1, .step_z = (uint32_t)-1};
    expect(xtr_road_draw_line(falling, 4, order, output, texture, &visit) &&
           !memcmp(output, (uint8_t[]){9,24,24,24}, sizeof output) &&
           visit.reads == 2 && visit.tile[1] == -129, "backward corner");

    visit = (Visit){0};
    const XtrRoadLine flat = {0};
    expect(xtr_road_draw_line(flat, 4, order, output, texture, &visit) &&
           !memcmp(output, (uint8_t[]){9,9,9,9}, sizeof output) && visit.reads == 1,
           "stationary sample");
    visit = (Visit){0};
    XtrRoadLine extended = rising;
    extended.tile_x = 127;
    extended.tile_z = 4;
    expect(xtr_road_draw_linear(extended, 4, output, grid, &visit) &&
           !memcmp(output, (uint8_t[]){11,22,22,22}, sizeof output) && visit.reads == 2,
           "wide tile-grid corner without row wrap");

    visit = (Visit){0};
    const XtrRoadLine sampled = {
        .step_x = (uint32_t)-512, .step_z = 512,
        .local_x = 65528u << 8, .local_z = 16382u << 8,
        .tile_x = 127, .tile_z = 4, .extra_fraction = 8,
    };
    expect(xtr_road_draw_linear(sampled, 4, output, grid, &visit) &&
           !memcmp(output, (uint8_t[]){11,22,22,22}, sizeof output) && visit.reads == 2,
           "sampled forward corner");

    visit = (Visit){0};
    const XtrRoadLine sampled_reverse = {
        .step_x = 257, .step_z = (uint32_t)-257,
        .local_x = 4, .local_z = 1, .tile_x = 128, .tile_z = 5, .extra_fraction = 8,
    };
    expect(xtr_road_draw_linear(sampled_reverse, 4, output, reverse_grid, &visit) &&
           !memcmp(output, (uint8_t[]){9,24,24,24}, sizeof output) && visit.reads == 2,
           "sampled backward corner with fractional carry");

    visit = (Visit){0};
    origin[0xfcu] = 19;
    after[0x3f00u] = 27;
    const XtrRoadLine jump = {
        .step_x = 3u * (1u << 22) + 256, .step_z = 2u * (1u << 22) + 256,
        .local_x = (1u << 24) - 1024, .tile_x = 127, .tile_z = 2, .extra_fraction = 8,
    };
    expect(xtr_road_draw_linear(jump, 2, output, jump_grid, &visit) &&
           output[0] == 19 && output[1] == 27 && visit.reads == 2,
           "far scanline skips multiple tiles and preserves signed grid coordinates");

    uint8_t span[64], expected[64];
    for (unsigned z = 0; z < 64; ++z)
        for (unsigned x = 0; x < 64; ++x)
            origin[z * 256 + x * 4] = (uint8_t)(x * 11 + z * 3);
    static const int32_t increments[] = {-65537, -16383, -317, 0, 317, 16383, 65537};
    for (unsigned x = 0; x < sizeof increments / sizeof *increments; ++x) {
        for (unsigned z = 0; z < sizeof increments / sizeof *increments; ++z) {
            const XtrRoadLine line = {.step_x = (uint32_t)-increments[z], .step_z = (uint32_t)increments[x],
                .local_x = (32u * 65536u + 127) * 4, .local_z = 32u * 65536u + 65530, .extra_fraction = 8};
            const unsigned count = abs(increments[x]) > 65535 || abs(increments[z]) > 65535 ? 16 : sizeof span;
            for (unsigned i = 0; i < count; ++i) {
                const unsigned column = (unsigned)((int32_t)line.local_x + (int32_t)i * increments[x] * 4) >> 18;
                const unsigned row = (unsigned)((int32_t)line.local_z + (int32_t)i * increments[z]) >> 16;
                expected[i] = origin[row * 256 + column * 4];
            }
            for (unsigned tail = 0; tail < 4; ++tail) {
                const unsigned width = count - tail;
                memset(span, 0x96, sizeof span);
                expect(xtr_road_draw_linear(line, width, span, single_tile, origin) &&
                       !memcmp(span, expected, width) && (width == sizeof span || span[width] == 0x96),
                       "sampled scanline in every direction and remainder");
            }
        }
    }
    XtrRoadColourCache *colours = NULL;
    uint32_t palette[256] = {0}, rgb[16];
    const XtrRoadLine gradient = {.step_z = 65536, .extra_fraction = 8};
    memset(origin, 51, sizeof origin);
    palette[51] = 0xff123456u;
    expect(xtr_road_prepare_colours(&colours, palette), "allocate RGB tiles");
    expect(xtr_road_draw_rgb(gradient, 16, rgb, single_tile, origin, colours, palette), "RGB tile span");
    for (unsigned i = 0; i < 16; ++i) expect(rgb[i] == palette[51], "RGB texture colour");
    palette[51] = 0xff789abcu;
    expect(xtr_road_prepare_colours(&colours, palette), "rotate RGB tile palette");
    expect(xtr_road_draw_rgb(gradient, 16, rgb, single_tile, origin, colours, palette), "recolour cached texture");
    for (unsigned i = 0; i < 16; ++i) expect(rgb[i] == palette[51], "updated RGB texture colour");

    xtr_road_reset_colours(colours);
    const XtrRoadLine vertical = {.step_x = (uint32_t)-65536, .extra_fraction = 8};
    for (unsigned row = 1; row < 16; ++row) origin[row * 256] = 52;
    palette[52] = 0xff987654u;
    for (unsigned update = 0; update < 2; ++update) {
        expect(xtr_road_prepare_colours(&colours, palette), "update both tile layouts");
        expect(xtr_road_draw_rgb(gradient, 16, rgb, single_tile, origin, colours, palette), "horizontal tile layout");
        for (unsigned i = 0; i < 16; ++i) expect(rgb[i] == palette[51], "horizontal texture colour");
        expect(xtr_road_draw_rgb(vertical, 16, rgb, single_tile, origin, colours, palette), "vertical tile layout");
        expect(rgb[0] == palette[51], "vertical first texel");
        for (unsigned i = 1; i < 16; ++i) expect(rgb[i] == palette[52], "vertical texture colour");
        palette[52] = 0xff654321u;
    }

    xtr_road_reset_colours(colours);
    origin[0] = XTR_SKY_INDEX;
    palette[XTR_SKY_INDEX] = 0xffddee00u;
    expect(xtr_road_draw_rgb(gradient, 16, rgb, single_tile, origin, colours, palette) &&
           rgb[0] == palette[XTR_SKY_INDEX] && rgb[1] == palette[51], "gradient in reused tile storage");
    palette[XTR_SKY_INDEX] = 0xffff1133u;
    expect(xtr_road_draw_rgb(gradient, 16, rgb, single_tile, origin, colours, palette) &&
           rgb[0] == palette[XTR_SKY_INDEX] && rgb[15] == palette[51], "gradient changes by output row");
    xtr_road_reset_colours(colours);
    memset(origin, 51, sizeof origin);
    memset(after, 52, sizeof after);
    memset(before, 53, sizeof before);
    palette[53] = 0xff998877u;
    uint32_t atlas_pixels[320];
    for (unsigned axis = 0; axis < 2; ++axis) {
        const unsigned width = axis ? 320 : 256;
        AtlasTiles tiles = {.second = after, .vertical = axis != 0};
        XtrRoadLine line = axis ? vertical : gradient;
        if (axis) line.local_z = 32u << 16;
        else line.local_x = 32u << 18;
        expect(xtr_road_prepare_colours(&colours, palette), "prepare cross-tile colours");
        expect(xtr_road_draw_rgb(line, width, atlas_pixels, atlas_grid, &tiles, colours, palette),
               "scan across tile and patch boundaries");
        for (unsigned i = 0; i < width; ++i)
            expect(atlas_pixels[i] == palette[i >= 32 && i < 96 ? 52 : 51], "cross-tile colour");
        palette[52] ^= 0x00110011u;
        expect(xtr_road_prepare_colours(&colours, palette) &&
               xtr_road_draw_rgb(line, width, atlas_pixels, atlas_grid, &tiles, colours, palette) &&
               atlas_pixels[32] == palette[52], "patch palette update");
        tiles.second = before;
        expect(xtr_road_prepare_colours(&colours, palette) &&
               xtr_road_draw_rgb(line, width, atlas_pixels, atlas_grid, &tiles, colours, palette) &&
               atlas_pixels[32] == palette[53] && atlas_pixels[96] == palette[51], "patch tile replacement");
    }
    xtr_road_free_colours(colours);
    return EXIT_SUCCESS;
}
