#include "race_sprite.h"

static uint32_t read_step(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
static bool sprite_rows_in_bounds(XtrSpriteBlit draw)
{
    if (!draw.rows || draw.rows > UINT16_MAX + 1u) return false;
    const unsigned steps = draw.rows - 1u;
    unsigned last = (uint16_t)draw.row_phase;
    if (steps) {
        /* Fraction carries affect the row after the add that produced them. */
        const unsigned fraction = (draw.row_phase >> 16) + (steps - 1u) * (draw.row_step >> 16);
        last += steps * (uint16_t)draw.row_step + draw.row_carry + (fraction >> 16);
    }
    return last < 0x8000u && last < draw.source_height;
}

static inline void draw_sprite_column(XtrSpriteBlit draw, uint8_t *output, const uint8_t *texels)
{
    uint32_t phase = draw.row_phase, carry = draw.row_carry;
    unsigned remaining = draw.rows - 1u;
    unsigned index;
    __asm__ volatile (
        "lsr.l #1,%[carry]\n"
        "1:\n\t"
        "move.b (%[texels],%[phase].w),%[index]\n\t"
        "beq.s 2f\n\t"
        "move.b %[index],(%[output])\n"
        "2:\n\t"
        "addx.l %[step],%[phase]\n\t"
        "suba.l %[stride],%[output]\n\t"
        "dbra %[remaining],1b"
        : [output] "+&a" (output), [phase] "+&d" (phase), [carry] "+&d" (carry),
          [remaining] "+&d" (remaining), [index] "=&d" (index)
        : [texels] "a" (texels), [step] "d" (draw.row_step), [stride] "a" ((uint32_t)draw.stride)
        : "cc", "memory");
}
#endif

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
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    const bool fast_rows = sprite_rows_in_bounds(draw);
#endif
    for (uint32_t x = 0; x < draw.columns; ++x) {
        if ((column >> 16) >= draw.source_width) return XTR_SPRITE_COLUMN;
        if (dest < drawn_bytes || dest < draw.stride || dest - draw.stride >= destination_size)
            return XTR_SPRITE_DESTINATION;
        const uint8_t *texels = source + (column >> 16) * draw.source_height;
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
        if (fast_rows) {
            draw_sprite_column(draw, destination + (dest - draw.stride), texels);
        } else
#endif
        {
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
        }
        column += column_step;
        dest += column_steps ? read_step(column_steps + x * 4u) : 1u;
    }
    return XTR_SPRITE_OK;
}
