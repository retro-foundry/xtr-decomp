#include "race_backdrop.h"
#include "frame_memory.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void expect(bool equal, const char *name)
{
    if (!equal) {
        fprintf(stderr, "race backdrop %s differs\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const XtrBackdropBand normal = xtr_backdrop_band(320, 209, 100, 60, 65, true, false);
    expect(normal.bottom == 75 && normal.clear_offset == 34560 && normal.clear_bytes == 6720,
           "normal panorama band");
    const XtrBackdropBand cover = xtr_backdrop_band(320, 209, 79, 197, 65, true, true);
    expect(cover.bottom == 208 && cover.clear_bytes == 0, "tall panorama clamp and cover");
    const XtrBackdropBand flat = xtr_backdrop_band(161, 201, 33, 44, 33, false, false);
    expect(flat.bottom == 44 && flat.clear_offset == 26887 && flat.clear_bytes == 160,
           "flat clear only full byte lanes");

    const XtrPanorama low = xtr_panorama_plan(320, 15, 158, false, false);
    expect(low.first_source == 8369 && low.first_destination == 4800 && low.height == 15 &&
           low.width == 320 && low.source_row_step == 2 && low.source_column_step == 60 &&
           xtr_panorama_source_size(low) == 27510, "low view wraps and uses even columns");
    const XtrPanorama high = xtr_panorama_plan(320, 31, 158, true, true);
    expect(high.first_source == 8399 && high.height == 30 && high.source_row_step == 1 &&
           high.source_column_step == 30, "tall view reads every source row");
    const XtrPanorama cut = xtr_panorama_plan(160, 5, 320, true, false);
    expect(cut.first_source == 29 && cut.first_destination == 800 && cut.height == 6,
           "near horizon crops the panorama");

    uint8_t source[31], pixels[12] = {0};
    for (unsigned i = 0; i < sizeof source; ++i) source[i] = (uint8_t)i;
    static const uint8_t steps[] = {
        0, 0, 0, 2, 255, 255, 255, 255, 0, 0, 0, 2, 0, 0, 0, 0
    };
    static const uint8_t image[] = {8, 20, 14, 26, 10, 22, 16, 28, 12, 24, 18, 30};
    const XtrPanorama sample = {12, 8, 3, 4, 2, 6};
    expect(xtr_panorama_draw(sample, pixels, sizeof pixels, source, sizeof source, steps) &&
           !memcmp(pixels, image, sizeof image), "signed column steps and bottom-up pixel order");
    expect(!xtr_panorama_draw(sample, pixels, sizeof pixels, source, sizeof source - 1, steps) &&
           !xtr_panorama_draw(sample, pixels, sizeof pixels - 1, source, sizeof source, steps),
           "invalid framebuffer and source bounds");
    uint8_t panorama[360 * 30] = {0}, wide[12] = {0};
    for (unsigned col = 0; col < 360; ++col)
        panorama[col * 30u + 29u] = (uint8_t)(col % 90u + 1u);
    const XtrPanorama centered = {29, 0, 1, 4, 1, 30};
    expect(xtr_panorama_draw_linear(centered, 12, 12, 1, wide, panorama) &&
           !memcmp(wide, (uint8_t[]){87,88,89,90,1,2,3,4,5,6,7,8}, sizeof wide),
           "wider panorama preserves centre and wraps added columns");
    enum { WIDTH = 13, PITCH = 16, HEIGHT = 14, SOURCE_ROWS = 7, ROAD_ROWS = 3, SCALE = 311 };
    uint8_t sampled[PITCH * HEIGHT];
    const XtrPanorama scaled = {29, 0, 3, 4, 2, 60};
    uint16_t clear = 0;
    for (unsigned i = 0; i < sizeof panorama; ++i)
        panorama[i] = (uint8_t)(i * 17 + i / 30);
    memset(sampled, 0xad, sizeof sampled);
    expect(xtr_panorama_draw_sampled(scaled, WIDTH, PITCH, HEIGHT, SOURCE_ROWS, ROAD_ROWS, SCALE,
                                     sampled, panorama, &clear) && clear == 5,
           "fractional panorama stops before the clear sky");
    for (unsigned y = clear; y < HEIGHT - ROAD_ROWS; ++y) {
        const unsigned sample_y = (HEIGHT - ROAD_ROWS - 1 - y) * SOURCE_ROWS / HEIGHT;
        for (unsigned x = 0; x < WIDTH; ++x) {
            int phase = (4 * SCALE + ((int)x - WIDTH / 2) * 512) % (360 * SCALE);
            if (phase < 0) phase += 360 * SCALE;
            const unsigned sample_x = (unsigned)phase / SCALE;
            expect(sampled[y * PITCH + x] == panorama[sample_x * 30 + 29 - sample_y * 2],
                   "fractional panorama wraps and repeats exactly");
        }
        expect(sampled[y * PITCH + WIDTH] == 0xad, "fractional panorama preserves pitch padding");
    }
    expect(sampled[(clear - 1u) * PITCH] == 0xad && sampled[(HEIGHT - ROAD_ROWS) * PITCH] == 0xad,
           "fractional panorama leaves other bands for the compositor");
    XtrPanoramaCache cache = {0};
    uint8_t cached[sizeof sampled];
    XtrPanorama native = {359 * 30 + 29, 0, 8, 4, 1, 30};
    for (unsigned reload = 0; reload < 2; ++reload) {
        for (unsigned step = 1; step <= 2; ++step) {
            uint16_t fast_clear = 0;
            native.source_column_step = 30 * step;
            memset(sampled, 0xad, sizeof sampled);
            memset(cached, 0xad, sizeof cached);
            expect(xtr_panorama_draw_sampled(native, WIDTH, PITCH, HEIGHT, HEIGHT, ROAD_ROWS, 256,
                                              sampled, panorama, &clear) &&
                   xtr_panorama_draw_sampled_cached(native, WIDTH, PITCH, HEIGHT, HEIGHT, ROAD_ROWS, 256,
                                                     cached, panorama, &fast_clear, &cache) &&
                   cache.rows && clear == fast_clear && !memcmp(cached, sampled, sizeof cached),
                   "cached panorama preserves wrapped and alternating columns");
        }
        for (unsigned i = 0; i < sizeof panorama; ++i) panorama[i] ^= 0x53;
        cache.source = NULL;
    }
    xtr_frame_free(cache.rows);
    return EXIT_SUCCESS;
}
