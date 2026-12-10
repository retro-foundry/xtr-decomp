#include "race_backdrop.h"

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
    return EXIT_SUCCESS;
}
