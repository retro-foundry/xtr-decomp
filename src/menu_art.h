#ifndef XTR_MENU_ART_H
#define XTR_MENU_ART_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_MENU_WIDTH = 320, XTR_MENU_HEIGHT = 256, XTR_MENU_PIXELS = XTR_MENU_WIDTH * XTR_MENU_HEIGHT,
    XTR_MENU_GRID = 32, XTR_MENU_BUTTONS = 5, XTR_MENU_PALETTE_COLORS = 256,
    XTR_MENU_FONT_BYTES = 5 * 80 * 64, XTR_MENU_BUTTON_ART_BYTES = 10 * 45 * 64,
    XTR_MENU_SMALL_BUTTON_ART_BYTES = 7 * 31 * 64,
};

typedef struct {
    uint8_t character, style;
} XtrMenuCell;

typedef struct {
    XtrMenuCell text[XTR_MENU_GRID * XTR_MENU_GRID];
    uint8_t modes[XTR_MENU_BUTTONS];
    uint8_t hidden_buttons;
} XtrMenuOverlay;

void xtr_menu_clear_text(XtrMenuOverlay *overlay);
bool xtr_menu_put_glyph(XtrMenuOverlay *overlay, unsigned character, unsigned col, unsigned row, unsigned style);
bool xtr_menu_select_button(XtrMenuOverlay *overlay, unsigned selected, unsigned mode);
void xtr_menu_draw_text(const XtrMenuOverlay *overlay, uint32_t screen[XTR_MENU_PIXELS],
    const uint8_t font[XTR_MENU_FONT_BYTES], const uint32_t palette[XTR_MENU_PALETTE_COLORS]);
void xtr_menu_draw_buttons(const XtrMenuOverlay *overlay, uint32_t screen[XTR_MENU_PIXELS],
    const uint8_t standard[XTR_MENU_BUTTON_ART_BYTES], const uint8_t small[XTR_MENU_SMALL_BUTTON_ART_BYTES],
    const uint32_t palette[XTR_MENU_PALETTE_COLORS]);

#ifdef __cplusplus
}
#endif
#endif
