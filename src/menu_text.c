#include "menu_text.h"
#include <stddef.h>

enum {
    FONT_BASE = 0x876630, FONT_TABLE = 0x87b5b6, FONT_BYTES = 0xa00,
    CREDIT_SCRIPT = 0x8773e4, CREDIT_PAGE = 0x8773e8, CREDIT_REPEAT = 0x8773f0, CREDIT_FIRST = 0x8773f4,
};

static uint8_t *at(XtrMenuMemory m, uint32_t address, uint32_t size)
{
    return m.span(m.context, address, size);
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint16_t read_word(XtrMenuMemory m, uint32_t address)
{
    return word(at(m, address, 2));
}

static uint32_t read_long(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = at(m, address, 4);
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void write_word(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    put16(at(m, address, 2), value);
}

static void write_long(XtrMenuMemory m, uint32_t address, uint32_t value)
{
    uint8_t *p = at(m, address, 4);
    put16(p, (uint16_t)(value >> 16));
    put16(p + 2, (uint16_t)value);
}

bool xtr_menu_text_length(XtrMenuMemory m, uint32_t text, uint32_t *length)
{
    for (uint32_t i = 0; i <= UINT16_MAX; ++i) {
        if (!*at(m, text + i, 1)) {
            *length = i;
            return true;
        }
    }
    return false;
}

uint32_t xtr_menu_select_font(XtrMenuMemory m, uint16_t font_index)
{
    const int32_t index = font_index & 0x8000u ? (int32_t)font_index - 65536 : font_index;
    const uint32_t font = read_long(m, FONT_TABLE + 4u * (uint32_t)index);
    write_long(m, XTR_MENU_TEXT_STYLE, font);
    return font;
}

static bool write_text(XtrMenuMemory m, uint32_t text, const char *literal, uint16_t column, uint16_t row,
                       uint16_t font_index, XtrMenuGlyph glyph, void *context, XtrMenuText *out)
{
    uint8_t *col_ptr = at(m, XTR_MENU_TEXT_COLUMN, 2);
    put16(col_ptr, column);
    write_word(m, XTR_MENU_TEXT_ROW, row);
    const uint32_t font = xtr_menu_select_font(m, font_index) - read_long(m, FONT_BASE);
    const uint32_t style = font / FONT_BYTES;
    *out = (XtrMenuText){0};
    for (unsigned i = 0; i <= UINT16_MAX; ++i) {
        const uint8_t ch = literal ? (uint8_t)literal[i] : *at(m, text + i, 1);
        if (!ch) return true;
        if (font % FONT_BYTES || !glyph(context, ch, column, row, style)) return false;
        *out = (XtrMenuText){.last_column = column, .drew = true};
        put16(col_ptr, ++column);
    }
    return false;
}

bool xtr_menu_write_text(XtrMenuMemory m, uint32_t text, uint16_t column, uint16_t row,
                         uint16_t font_index, XtrMenuGlyph glyph, void *context, XtrMenuText *out)
{
    return write_text(m, text, NULL, column, row, font_index, glyph, context, out);
}

XtrMenuLayout xtr_menu_layout(XtrMenuMemory m, uint32_t menu)
{
    return (XtrMenuLayout){
        .labels = read_long(m, menu), .values = read_long(m, menu + 8), .heading = read_long(m, menu + 12),
        .row = read_word(m, menu + 0x14), .count = read_word(m, menu + 0x18),
        .column = read_word(m, menu + 0x1a), .value_column = read_word(m, menu + 0x1c),
        .flags = read_word(m, menu + 0x1e),
    };
}

bool xtr_menu_measure_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    uint32_t length;
    if (!xtr_menu_text_length(m, f->a[0], &length)) return false;
    f->d[1] = 32u - length;
    f->d[0] = xtr_callback_shift_right(f, 32, f->d[1], 1);
    return true;
}

void xtr_menu_center_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    f->d[0] = xtr_callback_shift_right(f, 32, 32u - f->d[0], 1);
    write_word(m, XTR_MENU_TEXT_ROW, (uint16_t)f->d[0]);
    xtr_callback_test(f, 16, f->d[0]);
}

bool xtr_menu_print_literal_frame(XtrCallbackState *f, XtrMenuMemory m, const char *literal,
                                  XtrMenuGlyph glyph, void *context)
{
    const uint16_t row = (uint16_t)f->d[1];
    XtrMenuText result;
    if (!write_text(m, f->a[0], literal, (uint16_t)f->d[0], row, (uint16_t)f->d[2], glyph, context, &result))
        return false;
    f->d[0] &= 0xffffff00u;
    if (result.drew) {
        xtr_callback_word(&f->d[1], result.last_column);
        xtr_callback_word(&f->d[2], row);
        f->x = result.last_column == 0xffffu;
    }
    xtr_callback_test(f, 8, 0);
    return true;
}

bool xtr_menu_print_frame(XtrCallbackState *f, XtrMenuMemory m, XtrMenuGlyph glyph, void *context)
{
    return xtr_menu_print_literal_frame(f, m, NULL, glyph, context);
}
XtrMenuTextFault xtr_menu_credits_frame(XtrCallbackState *f, XtrMenuMemory m, XtrMenuGlyph glyph, void *context)
{
    const uint16_t countdown = read_word(m, XTR_MENU_CREDIT_DELAY);
    xtr_callback_test(f, 16, countdown);
    if (countdown) return (XtrMenuTextFault){0};
    write_long(m, 0x876418, 0xb298);
    xtr_callback_test(f, 32, 0xb298);
    for (unsigned i = 0; i <= UINT16_MAX; ++i) {
        const XtrMenuCredit credit = xtr_menu_credit_next(m);
        if (credit.stage != XTR_CREDIT_TEXT) {
            f->a[0] = credit.next_script;
            f->d[0] = 0;
            if (credit.stage == XTR_CREDIT_DELAY) xtr_callback_test(f, 32, credit.next_script);
            else xtr_callback_test(f, 16, 0);
            return (XtrMenuTextFault){0};
        }
        f->a[0] = credit.line.text;
        f->d[2] = credit.line.style;
        if (!xtr_menu_measure_frame(f, m)) return (XtrMenuTextFault){"unterminated FrontEnd text", f->a[0]};
        const uint16_t row = read_word(m, XTR_MENU_CREDIT_ROW);
        xtr_callback_word(&f->d[1], row);
        if (!xtr_menu_print_frame(f, m, glyph, context))
            return (XtrMenuTextFault){"unsupported FrontEnd text layout", f->a[0]};
        write_word(m, XTR_MENU_CREDIT_ROW, (uint16_t)xtr_callback_sum(f, 16, row, 1, false));
    }
    return (XtrMenuTextFault){"unterminated FrontEnd credit page", f->a[0]};
}

XtrStyledText xtr_menu_styled_text(XtrMenuMemory m, uint32_t label)
{
    return (XtrStyledText){.text = label + 1, .style = *at(m, label, 1)};
}

XtrMenuCredit xtr_menu_credit_next(XtrMenuMemory m)
{
    uint32_t page = read_long(m, CREDIT_PAGE);
    if (!page) {
        const uint32_t script = read_long(m, CREDIT_SCRIPT);
        page = read_long(m, script);
        write_long(m, CREDIT_PAGE, page);
        if (!page) {
            write_word(m, CREDIT_REPEAT, 256);
            write_long(m, CREDIT_SCRIPT, CREDIT_FIRST);
            write_word(m, XTR_MENU_CREDIT_ROW, 0);
            write_word(m, XTR_MENU_CREDIT_DELAY, 0);
            return (XtrMenuCredit){.stage = XTR_CREDIT_RESTART, .next_script = script + 4};
        }
        write_word(m, XTR_MENU_CREDIT_ROW, read_word(m, script + 4));
        write_long(m, CREDIT_SCRIPT, script + 6);
    }
    const uint32_t label = read_long(m, page);
    if (label) {
        write_long(m, CREDIT_PAGE, page + 4);
        return (XtrMenuCredit){.stage = XTR_CREDIT_TEXT, .line = xtr_menu_styled_text(m, label)};
    }
    write_long(m, CREDIT_PAGE, 0);
    const uint32_t script = read_long(m, CREDIT_SCRIPT);
    write_word(m, XTR_MENU_CREDIT_DELAY, read_word(m, script));
    write_long(m, CREDIT_SCRIPT, script + 2);
    return (XtrMenuCredit){.stage = XTR_CREDIT_DELAY, .next_script = script + 2};
}
