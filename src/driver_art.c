#include "driver_art.h"

#include <string.h>

static void masked_art(uint8_t *dst, const uint8_t *art, unsigned w, unsigned h, unsigned driver)
{
    /* Each bank has the eight driver images followed by their shared mask. */
    const uint8_t *src = art + driver * w * h, *mask = art + XTR_DRIVER_COUNT * w * h;
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x)
            dst[x] = (uint8_t)((dst[x] & ~mask[x]) | (src[x] & mask[x]));
        src += w;
        mask += w;
        dst += XTR_MENU_WIDTH;
    }
}

static void draw_driver(uint8_t *panel, const XtrDriverArt *art, unsigned driver)
{
    masked_art(panel + 8 * XTR_MENU_WIDTH + 8, art->portrait, 48, 52, driver);
    masked_art(panel + 6 * XTR_MENU_WIDTH + 74, art->name, 80, 16, driver);
    masked_art(panel + 35 * XTR_MENU_WIDTH + 68, art->vehicle, 80, 64, driver);
}

void xtr_draw_season_driver(uint8_t indices[XTR_MENU_PIXELS], const XtrDriverArt *art, unsigned driver)
{
    /* The garage uses the first panel with a 48-row vertical offset. */
    draw_driver(indices + 48 * XTR_MENU_WIDTH, art, driver);
}

void xtr_draw_driver_grid(uint8_t indices[XTR_MENU_PIXELS], const XtrDriverArt *art, const XtrDriverGrid *grid)
{
    for (unsigned i = 0; i < XTR_DRIVER_PADS; ++i) {
        uint8_t *panel = indices + (i / 2) * 111 * XTR_MENU_WIDTH + (i % 2) * 160;
        if (i >= grid->count) {
            for (unsigned y = 0; y < 111; ++y)
                memcpy(panel + y * XTR_MENU_WIDTH, art->inactive + y * 160, 160);
            continue;
        }
        const XtrDriverTile tile = grid->players[i];
        draw_driver(panel, art, tile.driver);
        if (tile.confirmed)
            for (unsigned y = 0; y < 111; ++y)
                for (unsigned x = 0; x < 160; ++x)
                    panel[y * XTR_MENU_WIDTH + x] |= art->confirmed[y * 160 + x];
        const uint8_t *src = art->markers + i * 32 * 26;
        uint8_t *dst = indices + 223 * XTR_MENU_WIDTH + 83 + tile.driver * 28;
        for (unsigned y = 0; y < 26; ++y)
            for (unsigned x = 0; x < 32; ++x) {
                const unsigned index = src[y * 32 + x];
                if (index)
                    dst[y * XTR_MENU_WIDTH + x] = (uint8_t)(240 + index);
            }
    }
}
