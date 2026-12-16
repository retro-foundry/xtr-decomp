#include "race_backdrop.h"
#include "race_canvas.h"
#include <string.h>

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

bool xtr_panorama_draw_linear(XtrPanorama plot, uint16_t width, uint16_t pitch, uint16_t height,
                              uint8_t *destination, const uint8_t *source)
{
    /* The two 360-column halves of the background are identical. Keep
     * the original centre sample, then wrap the added columns at 360. */
    if (!plot.width || width < plot.width || pitch < width) return false;
    const unsigned bottom = plot.first_destination / plot.width;
    if (!plot.height) return true;
    if (bottom >= height || plot.height > bottom + 1u) return false;
    const int step = (int)(plot.source_column_step / 30u);
    const int left = ((int)width - (int)plot.width) / 2;
    int first = ((int)(plot.first_source / 30u) - left * step) % 360;
    if (first < 0) first += 360;
    for (unsigned y = 0; y < plot.height; ++y) {
        uint8_t *row = destination + (bottom - y) * pitch;
        const uint8_t *texel = source + 29u - y * plot.source_row_step;
        int col = first;
        for (unsigned x = 0; x < width; ++x) {
            row[x] = texel[col * 30];
            col += step;
            if (col >= 360) col -= 360;
        }
    }
    return true;
}

bool xtr_panorama_draw_sampled(XtrPanorama plot, uint16_t width, uint16_t pitch, uint16_t height, uint16_t source_rows,
                               uint16_t road_rows, unsigned x_scale, uint8_t *destination, const uint8_t *source,
                               uint16_t *clear_rows)
{
    if (!source_rows || !x_scale || width > XTR_RACE_MAX_COLUMNS || pitch < width || road_rows >= height) return false;
    uint16_t offsets[XTR_RACE_MAX_COLUMNS];
    const unsigned sky_rows = height - 1u - road_rows;
    const unsigned step = plot.source_column_step / 30u;
    const int period = 360 * (int)x_scale;
    const int centre = (int)(plot.first_source / 30u + plot.width / 2u * step);
    const int dx = 256 * (int)step;
    int phase = (centre * (int)x_scale - (width / 2) * dx) % period;
    if (phase < 0) phase += period;
    const unsigned step_columns = (unsigned)dx / x_scale;
    const unsigned step_offset = (step_columns % 360u) * 30u;
    const unsigned step_remainder = (unsigned)dx - step_columns * x_scale;
    const unsigned first_column = (unsigned)phase / x_scale;
    unsigned offset = first_column * 30u;
    unsigned remainder = (unsigned)phase - first_column * x_scale;
    /* The original panorama repeats every 360 columns. Carry the
       fractional step between output pixels instead of dividing each one. */
    for (unsigned x = 0; x < width; ++x) {
        offsets[x] = (uint16_t)offset;
        offset += step_offset;
        remainder += step_remainder;
        if (remainder >= x_scale) {
            remainder -= x_scale;
            offset += 30u;
        }
        if (offset >= 360u * 30u) offset -= 360u * 30u;
    }
    const unsigned row_step = source_rows / height, row_remainder = source_rows % height;
    unsigned y = 0, previous = 30, native_y = 0;
    remainder = 0;
    for (; y <= sky_rows; ++y) {
        const unsigned texel = native_y * plot.source_row_step;
        if (texel >= 30u || native_y >= plot.height) break;
        uint8_t *row = destination + (sky_rows - y) * pitch;
        if (texel == previous) memcpy(row, row + pitch, width);
        else {
            const uint8_t *colour = source + 29u - texel;
            for (unsigned x = 0; x < width; ++x) row[x] = colour[offsets[x]];
            previous = texel;
        }
        native_y += row_step;
        remainder += row_remainder;
        if (remainder >= height) {
            remainder -= height;
            ++native_y;
        }
    }
    *clear_rows = (uint16_t)(sky_rows + 1u - y);
    return true;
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
