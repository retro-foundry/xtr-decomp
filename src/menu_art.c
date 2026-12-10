#include "menu_art.h"

#include <string.h>

enum { FONT_STYLES = 5, STYLE_GLYPHS = 80, GLYPH_SIDE = 8, GLYPH_PIXELS = GLYPH_SIDE * GLYPH_SIDE,
       BUTTON_MODES = 3, BUTTON_WIDTH = 64 };

void xtr_menu_clear_text(XtrMenuOverlay *overlay)
{
    /* $87b6e2: clear the text independently of the button selection. */
    memset(overlay->text, 0, sizeof overlay->text);
}

bool xtr_menu_put_glyph(XtrMenuOverlay *overlay, unsigned character, unsigned col, unsigned row, unsigned style)
{
    /* $87b5ce maps lowercase input and uses space for an underscore. */
    if (character >= 'a' && character <= 'z')
        character -= 'a' - 'A';
    if (character == '_')
        character = ' ';
    if (col >= XTR_MENU_GRID || row >= XTR_MENU_GRID || style >= FONT_STYLES ||
        character < ' ' || character >= ' ' + STYLE_GLYPHS)
        return false;
    overlay->text[row * XTR_MENU_GRID + col] = (XtrMenuCell){(uint8_t)(character - ' '), (uint8_t)style};
    return true;
}

bool xtr_menu_select_button(XtrMenuOverlay *overlay, unsigned selected, unsigned mode)
{
    /* $86f118: restore normal art in the other slots. */
    if (selected >= XTR_MENU_BUTTONS || mode >= BUTTON_MODES)
        return false;
    memset(overlay->modes, 0, sizeof overlay->modes);
    overlay->modes[selected] = (uint8_t)mode;
    return true;
}

void xtr_menu_draw_text(const XtrMenuOverlay *overlay, uint32_t screen[XTR_MENU_PIXELS],
    const uint8_t font[XTR_MENU_FONT_BYTES], const uint32_t palette[XTR_MENU_PALETTE_COLORS])
{
    for (unsigned row = 0; row < XTR_MENU_GRID; ++row) {
        for (unsigned col = 0; col < XTR_MENU_GRID; ++col) {
            const XtrMenuCell cell = overlay->text[row * XTR_MENU_GRID + col];
            if (!cell.character)
                continue;
            const uint8_t *glyph = font + (cell.style * STYLE_GLYPHS + cell.character) * GLYPH_PIXELS;
            uint32_t *dst = screen + row * GLYPH_SIDE * XTR_MENU_WIDTH + 32 + col * GLYPH_SIDE;
            for (unsigned y = 0; y < GLYPH_SIDE; ++y)
                for (unsigned x = 0; x < GLYPH_SIDE; ++x) {
                    const unsigned index = glyph[y * GLYPH_SIDE + x];
                    if (index)
                        dst[y * XTR_MENU_WIDTH + x] = palette[240 + index];
                }
        }
    }
}

static void draw_button(uint32_t *dst, const uint32_t *palette, const uint8_t *art,
                        unsigned h, unsigned count, unsigned variant, unsigned mode)
{
    const uint8_t *pixels = art + (mode * count + variant) * h * BUTTON_WIDTH;
    const uint8_t *mask = art + count * BUTTON_MODES * h * BUTTON_WIDTH;
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < BUTTON_WIDTH; ++x) {
            const unsigned pixel = y * BUTTON_WIDTH + x;
            if (mask[pixel])
                dst[y * XTR_MENU_WIDTH + x] = palette[pixels[pixel]];
        }
}

void xtr_menu_draw_buttons(const XtrMenuOverlay *overlay, uint32_t screen[XTR_MENU_PIXELS],
    const uint8_t standard[XTR_MENU_BUTTON_ART_BYTES], const uint8_t small[XTR_MENU_SMALL_BUTTON_ART_BYTES],
    const uint32_t palette[XTR_MENU_PALETTE_COLORS])
{
    for (unsigned i = 0; i < 3; ++i)
        if (!(overlay->hidden_buttons & (1u << i)))
            draw_button(screen + 4 * XTR_MENU_WIDTH + 32 + i * 96, palette, standard, 45, 3, i, overlay->modes[i]);
    for (unsigned i = 0; i < 2; ++i)
        if (!(overlay->hidden_buttons & (1u << (i + 3))))
            draw_button(screen + 221 * XTR_MENU_WIDTH + 32 + i * 192, palette, small, 31, 2, i, overlay->modes[i + 3]);
}
