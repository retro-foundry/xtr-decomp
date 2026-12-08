#include "race_backdrop.h"

static int16_t signed_word(uint16_t word)
{
    return (int16_t)((word & 0x8000u) ? (int32_t)word - 65536 : word);
}

XtrBackdropBand xtr_backdrop_band(uint16_t width, uint16_t height, uint16_t previous,
                                   uint16_t current, uint16_t horizon, bool panorama, bool tall_view)
{
    const uint16_t last = (uint16_t)(height - 1);
    uint16_t bottom = current;
    uint16_t clear_rows = (uint16_t)(previous - horizon);
    if (panorama) {
        const unsigned margin = tall_view ? 30 : 15;
        bottom = (uint16_t)(bottom + margin);
        if (signed_word(bottom) > signed_word(last))
            bottom = last;
        clear_rows = (uint16_t)(clear_rows - margin);
    }
    XtrBackdropBand band = {.bottom = bottom};
    if (!(clear_rows & 0x8000u)) {
        band.clear_offset = (uint32_t)last * width - (uint32_t)previous * width;
        /* The original used 48-byte stores followed by 16-byte stores. */
        band.clear_bytes = ((uint32_t)(clear_rows + 1u) * width) & ~UINT32_C(15);
    }
    return band;
}

XtrPanorama xtr_panorama_plan(uint16_t width, uint16_t bottom, uint16_t view_heading,
                              bool dense_columns, bool tall_view)
{
    const unsigned half_view = width > 160 ? width / 2 : width;
    uint16_t column = (uint16_t)((view_heading >> 1) - half_view);
    if (signed_word(column) < 0)
        column += 360;
    if (signed_word(column) >= 360)
        column -= 360;
    if (!dense_columns)
        column &= 0xfffeu;
    const unsigned image_height = tall_view ? 30 : 15;
    const uint32_t rows = signed_word(bottom) >= (int)image_height ? image_height : (uint32_t)bottom + 1u;
    return (XtrPanorama){
        .first_source = (uint32_t)((int32_t)signed_word((uint16_t)(column * 30u)) + 29),
        .first_destination = (uint32_t)bottom * width,
        .height = rows, .width = width,
        .source_row_step = tall_view ? 1u : 2u, .source_column_step = dense_columns ? 30u : 60u,
    };
}

uint64_t xtr_panorama_source_size(XtrPanorama plot)
{
    return plot.width ? (uint64_t)plot.first_source +
                        (uint64_t)(plot.width - 1u) * plot.source_column_step + 1u : 0;
}

static uint32_t read_step(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool xtr_panorama_draw(XtrPanorama plot, uint8_t *destination, size_t destination_size,
                         const uint8_t *source, size_t source_size, const uint8_t *column_steps)
{
    if (!plot.width || !plot.height)
        return true;
    const uint32_t upper_row = plot.width * (plot.height - 1u);
    if (xtr_panorama_source_size(plot) > source_size ||
        plot.first_source < plot.source_row_step * (plot.height - 1u))
        return false;
    size_t src = plot.first_source;
    uint32_t dst = plot.first_destination;
    for (uint32_t col = 0; col < plot.width; ++col) {
        if (dst < upper_row || dst >= destination_size)
            return false;
        for (uint32_t row = 0; row < plot.height; ++row)
            destination[dst - row * plot.width] = source[src - row * plot.source_row_step];
        src += plot.source_column_step;
        dst += read_step(column_steps + col * 4u);
    }
    return true;
}
