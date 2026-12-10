#include "race_sprite.h"

static uint32_t read_step(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

XtrSpriteResult xtr_draw_sprite(XtrSpriteBlit draw, uint8_t *destination, size_t destination_size,
                                const uint8_t *source, const uint8_t *column_steps)
{
    uint32_t column = draw.column_phase;
    if (draw.mirror)
        /* Reflection starts one fractional unit below the right edge,
         * using the original $ffff word beside the stored sprite width. */
        column = ((uint32_t)draw.source_width << 16) - 1u - column;
    const uint32_t column_step = draw.mirror ? 0u - draw.column_step : draw.column_step;
    uint32_t dest = draw.before_first_pixel;
    const uint64_t drawn_bytes = (uint64_t)draw.rows * draw.stride;
    if (!draw.stride)
        return XTR_SPRITE_DESTINATION;
    for (uint32_t x = 0; x < draw.columns; ++x) {
        if ((column >> 16) >= draw.source_width) return XTR_SPRITE_COLUMN;
        if (dest < drawn_bytes || dest < draw.stride || dest - draw.stride >= destination_size)
            return XTR_SPRITE_DESTINATION;
        const uint8_t *texels = source + (column >> 16) * draw.source_height;
        uint32_t phase = draw.row_phase, carry = draw.row_carry;
        size_t pixel = dest;
        for (uint32_t y = 0; y < draw.rows; ++y) {
            const uint16_t row = (uint16_t)phase;
            if ((row & 0x8000u) || row >= draw.source_height)
                return XTR_SPRITE_ROW;
            const uint8_t index = texels[row];
            pixel -= draw.stride;
            if (index)
                destination[pixel] = index;
            /* The fraction lives in the high word. Its carry contributes
             * to the integer on the following add, after the next sample. */
            const uint64_t next = (uint64_t)phase + draw.row_step + carry;
            phase = (uint32_t)next;
            carry = (uint32_t)(next >> 32);
        }
        column += column_step;
        dest += column_steps ? read_step(column_steps + x * 4u) : 1u;
    }
    return XTR_SPRITE_OK;
}
