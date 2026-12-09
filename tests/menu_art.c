#include "menu_art.h"

#include <stdlib.h>

static uint32_t screen[XTR_MENU_PIXELS], palette[XTR_MENU_PALETTE_COLORS];
static uint8_t font[XTR_MENU_FONT_BYTES], standard[XTR_MENU_BUTTON_ART_BYTES], small[XTR_MENU_SMALL_BUTTON_ART_BYTES];

int main(void)
{
    XtrMenuOverlay overlay = {0};
    const unsigned glyph = (4 * 80 + 'A' - ' ') * 64;
    const unsigned corners[] = {4 * 320 + 32, 4 * 320 + 128, 4 * 320 + 224,
                                221 * 320 + 32, 221 * 320 + 224};
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = 0xff010000u + i;
    for (unsigned i = 0; i < XTR_MENU_PIXELS; ++i)
        screen[i] = 0x11223344;
    for (unsigned i = 0; i < 9; ++i)
        standard[i * 45 * 64] = (uint8_t)(i + 10);
    for (unsigned i = 0; i < 6; ++i)
        small[i * 31 * 64] = (uint8_t)(i + 20);
    standard[9 * 45 * 64] = small[6 * 31 * 64] = 1;
    font[glyph] = 3;
    font[glyph + 63] = 15;
    if (!xtr_menu_select_button(&overlay, 1, 2) || xtr_menu_select_button(&overlay, 5, 2))
        return EXIT_FAILURE;
    xtr_menu_draw_buttons(&overlay, screen, standard, small, palette);
    if (screen[corners[0]] != palette[10] || screen[corners[1]] != palette[17] ||
        screen[corners[2]] != palette[12] || screen[corners[3]] != palette[20] ||
        screen[corners[4]] != palette[21] || screen[corners[1] + 1] != 0x11223344)
        return EXIT_FAILURE;
    if (!xtr_menu_select_button(&overlay, 4, 1) || xtr_menu_select_button(&overlay, 3, 3))
        return EXIT_FAILURE;
    if (!xtr_menu_put_glyph(&overlay, 'a', 31, 31, 4) || xtr_menu_put_glyph(&overlay, 'A', 32, 31, 4) ||
        xtr_menu_put_glyph(&overlay, 'A', 31, 32, 4) || xtr_menu_put_glyph(&overlay, 'A', 31, 31, 5))
        return EXIT_FAILURE;
    xtr_menu_draw_text(&overlay, screen, font, palette);
    const unsigned text = 248 * 320 + 280, end = 255 * 320 + 287;
    if (screen[text] != palette[243] || screen[end] != palette[255] || screen[text + 1] != 0x11223344)
        return EXIT_FAILURE;
    if (!xtr_menu_put_glyph(&overlay, '_', 31, 31, 0))
        return EXIT_FAILURE;
    screen[text] = 0x11223344;
    xtr_menu_draw_text(&overlay, screen, font, palette);
    if (screen[text] != 0x11223344 || !xtr_menu_put_glyph(&overlay, 'A', 31, 31, 4))
        return EXIT_FAILURE;
    xtr_menu_clear_text(&overlay);
    xtr_menu_draw_text(&overlay, screen, font, palette);
    xtr_menu_draw_buttons(&overlay, screen, standard, small, palette);
    return screen[text] == 0x11223344 && screen[corners[1]] == palette[11] &&
           screen[corners[4]] == palette[23] ? EXIT_SUCCESS : EXIT_FAILURE;
}
