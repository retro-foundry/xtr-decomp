#include "race_palette.h"

static uint16_t read16(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] << 8 | data[1]);
}

static void write16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)(value >> 8);
    data[1] = (uint8_t)value;
}

XtrPaletteWords xtr_split_course_rgb(uint32_t rgb)
{
    /* $91968e: sprite and display-list templates still use the two
     * nibble words. The SDL palette itself stays packed RGB. */
    return (XtrPaletteWords){
        .high = (uint16_t)(((rgb >> 12) & 0xf00u) | ((rgb >> 8) & 0xf0u) | ((rgb >> 4) & 0xfu)),
        .low = (uint16_t)(((rgb >> 8) & 0xf00u) | ((rgb >> 4) & 0xf0u) | (rgb & 0xfu)),
    };
}

static uint32_t colour(const uint8_t *authored, unsigned entry)
{
    const uint8_t *p = authored + 4 * (entry - XTR_COURSE_PALETTE_FIRST);
    return (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

XtrPaletteStep xtr_course_palette_tick(uint8_t *range, size_t size,
    const uint8_t authored[XTR_COURSE_PALETTE_SIZE * 4], uint32_t live[XTR_COURSE_PALETTE_SIZE])
{
    /* $91dbf6: the original decrements the 16-bit delay, resets it when
     * negative, and rotates one position before writing the authored colours. */
    if (size < 10)
        return XTR_PALETTE_INVALID;
    const uint16_t pending = (uint16_t)(read16(range + 4) - 1u);
    if (!(pending & 0x8000u)) {
        write16(range + 4, pending);
        return XTR_PALETTE_HELD;
    }
    const unsigned count = read16(range + 8), old_phase = read16(range + 6);
    const int explicit_list = read16(range) != 0;
    const unsigned entries = explicit_list ? count : 2;
    if (!count || old_phase >= count || entries > (size - 10) / 2)
        return XTR_PALETTE_INVALID;
    for (unsigned i = 0; i < entries; ++i) {
        const unsigned index = read16(range + 10 + 2 * i);
        if (index < XTR_COURSE_PALETTE_FIRST || index >= XTR_COURSE_PALETTE_FIRST + XTR_COURSE_PALETTE_SIZE)
            return XTR_PALETTE_INVALID;
    }
    const unsigned first = read16(range + 10);
    if (!explicit_list && read16(range + 12) + 1u != first + count)
        return XTR_PALETTE_INVALID;

    const unsigned phase = old_phase + 1 == count ? 0 : old_phase + 1;
    write16(range + 4, read16(range + 2));
    write16(range + 6, (uint16_t)phase);
    unsigned cursor = phase;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned source = explicit_list ? read16(range + 10 + 2 * i) : first + i;
        const unsigned dest = explicit_list ? read16(range + 10 + 2 * cursor) : first + cursor;
        live[dest - XTR_COURSE_PALETTE_FIRST] = colour(authored, source);
        if (++cursor == count)
            cursor = 0;
    }
    return XTR_PALETTE_ROTATED;
}
