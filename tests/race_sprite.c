#include "race_sprite.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void expect(bool pass, const char *label)
{
    if (!pass) {
        fprintf(stderr, "sprite %s differs\n", label);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    static const uint8_t art[] = {11, 12, 13, 14, 21, 0, 23, 24};
    static const uint8_t layout[] = {0,0,0,2, 0,0,0,0};
    uint8_t raster[16];
    const XtrSpriteBlit base = {
        .stride = 4, .source_width = 2, .source_height = 4,
        .columns = 2, .rows = 4, .before_first_pixel = 16,
        .column_step = 0x10000u, .row_step = 1,
    };
    memset(raster, 99, sizeof raster);
    expect(xtr_draw_sprite(base,raster,sizeof raster,art,layout) == XTR_SPRITE_OK &&
           !memcmp(raster, (uint8_t[]){14,99,24,99, 13,99,23,99, 12,99,99,99, 11,99,21,99}, 16),
           "column order and transparency");
    XtrSpriteBlit flipped = base;
    flipped.mirror = true;
    memset(raster, 99, sizeof raster);
    expect(xtr_draw_sprite(flipped,raster,sizeof raster,art,layout) == XTR_SPRITE_OK &&
           !memcmp(raster, (uint8_t[]){24,99,14,99, 23,99,13,99, 99,99,12,99, 21,99,11,99}, 16),
           "mirrored columns");
    XtrSpriteBlit half = base;
    half.columns = 1;
    half.row_step = 0x80000000u;
    memset(raster, 99, sizeof raster);
    expect(xtr_draw_sprite(half,raster,sizeof raster,art,layout) == XTR_SPRITE_OK &&
           raster[12] == 11 && raster[8] == 11 && raster[4] == 11 && raster[0] == 12,
           "delayed fractional carry");
    half.row_phase = 0x80000001u;
    half.row_carry = true;
    expect(xtr_draw_sprite(half,raster,sizeof raster,art,layout) == XTR_SPRITE_OK &&
           raster[12] == 12 && raster[8] == 13 && raster[4] == 14 && raster[0] == 14,
           "clipped start with carry");
    half.before_first_pixel = 15;
    expect(xtr_draw_sprite(half,raster,sizeof raster,art,layout) == XTR_SPRITE_DESTINATION, "out-of-bounds plot");

    flipped.rows = 1;
    flipped.column_step = 0x8000u;
    flipped.columns = 4;
    static const uint8_t four_columns[] = {0,0,0,1, 0,0,0,1, 0,0,0,1, 0,0,0,1};
    expect(xtr_draw_sprite(flipped, raster, sizeof raster, art, four_columns) == XTR_SPRITE_OK &&
           !memcmp(raster + 12, (uint8_t[]){21,21,11,11}, 4), "mirrored fractional far edge");
    static const uint8_t rgb_art[] = {11, 12, 13, 14, 21, 0, 32, 24};
    static const uint32_t rgb_gradient[] = {0xff000011u, 0xff000022u, 0xff000033u, 0xff000044u};
    uint32_t rgb[20], palette[256];
    for (unsigned i = 0; i < 256; ++i) palette[i] = 0xaabbcc00u | i;
    for (unsigned i = 0; i < 20; ++i) rgb[i] = palette[99];
    expect(xtr_draw_sprite_rgb(base, rgb, 5, 4, 4, rgb_art, palette, rgb_gradient) == XTR_SPRITE_OK &&
           rgb[0] == palette[14] && rgb[1] == palette[24] && rgb[4] == palette[99] &&
           rgb[6] == rgb_gradient[1] && rgb[11] == palette[99] && rgb[16] == palette[21],
           "RGB gradient, transparency and padded pitch");
    return EXIT_SUCCESS;
}
