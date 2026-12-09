#include "finish_screen.h"

enum {
    DISPLAY = 0x876418, MENU_DISPLAY = 0xa918, AWARD_DISPLAY = 0xc480,
    UNQUALIFIED_DISPLAY = 0xdf60, BONUS_DISPLAY = 0xbb8c,
    RESULTS_CONFIRM = 0x877a51, RESULTS_HELD = 0x877a52, AWARD_CONFIRM = 0x8784e0,
    RANKED_ROSTER = 0x878314, NEXT_MENU = 0x876894, MENU_MOUSE = 0x87645a, MENU_RESET = 0x8768c7,
};

static uint8_t *byte(XtrMenuMemory m, uint32_t address)
{
    return m.span(m.context, address, 1);
}

static uint16_t word(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = m.span(m.context, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static void put_word(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = m.span(m.context, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void put_long(XtrMenuMemory m, uint32_t address, uint32_t value)
{
    put_word(m, address, (uint16_t)(value >> 16));
    put_word(m, address + 2, (uint16_t)value);
}

XtrFinishPresentation xtr_begin_finish_screen(XtrMenuMemory m, XtrFinishScreen screen)
{
    XtrFinishPresentation result = {0};
    if (screen == XTR_FINISH_AWARD) {
        /* The caller has already sorted the original ranking table. */
        for (unsigned i = 0; i < 3; ++i) {
            const uint32_t slot = RANKED_ROSTER + 4 * i;
            const uint32_t driver = (uint32_t)word(m, slot) << 16 | word(m, slot + 2);
            if (word(m, driver)) {
                result.place = i;
                break;
            }
        }
        result.caption = (XtrPreviewLine){.text = 0x8784e2, .row = 30, .style = 3, .centered = true};
        result.has_caption = true;
        *byte(m, AWARD_CONFIRM) = 0;
        put_long(m, DISPLAY, AWARD_DISPLAY);
    } else {
        if (screen == XTR_FINISH_UNQUALIFIED) {
            result.caption = (XtrPreviewLine){.text = 0x878571, .row = 16, .style = 4, .centered = true};
            result.has_caption = true;
        }
        put_long(m, DISPLAY, screen == XTR_FINISH_BONUS ? BONUS_DISPLAY : UNQUALIFIED_DISPLAY);
        *byte(m, RESULTS_HELD) = 0xff;
        *byte(m, RESULTS_CONFIRM) = 0;
    }
    return result;
}

bool xtr_finish_screen_confirmed(XtrMenuMemory m, XtrFinishScreen screen)
{
    const bool award = screen == XTR_FINISH_AWARD;
    uint8_t *confirm = byte(m, award ? AWARD_CONFIRM : RESULTS_CONFIRM);
    if (!award || !*confirm)
        xtr_poll_menu_fire(m, award ? XTR_MENU_AWARD_FIRE : XTR_MENU_RESULTS_FIRE);
    return *confirm != 0;
}

void xtr_close_finish_screen(XtrMenuMemory m, XtrFinishScreen screen)
{
    put_long(m, DISPLAY, MENU_DISPLAY);
    if (screen == XTR_FINISH_AWARD) {
        put_word(m, NEXT_MENU, 1);
        put_long(m, MENU_MOUSE, 0);
        *byte(m, MENU_RESET) = 0xff;
    }
}
