#include "frontend_menu_draw.h"
#include "frontend_startup.h"
#include "menu_flow.h"
#include "menu_ram.h"

enum {
    ACTIVE_MENU = 0x876a72, MAIN_MENU = 0x876a80, CONTROL_MENU = 0x877e30, SETUP_MENU = 0x876b84,
    SELECTED_PLAYER = 0x877ee4, SELECTED_INPUT = 0x877ee6, KEYBOARD_ROW = 0x877f72,
    KEY_LABELS = 0x878184, LONG_KEY_NAMES = 0x8781f4, UNBOUND = 0x878176,
    FIRST_BINDING_ROW = 9, BINDING_COL = 13, BINDING_LABEL_STYLE = 3, BINDING_VALUE_STYLE = 4,
};

static bool glyph(void *context, uint8_t ch, uint16_t col, uint16_t row, uint32_t style)
{
    return xtr_frontend_art_glyph(context, ch, col, row, style);
}

XtrMenuTextFault xtr_front_menu_text(const XtrFrontMenuDraw *h)
{
    return xtr_menu_print_frame(h->frame, h->memory, glyph, h->art)
        ? (XtrMenuTextFault){0} : (XtrMenuTextFault){"unsupported FrontEnd text layout", h->frame->a[0]};
}

static XtrMenuTextFault measure(const XtrFrontMenuDraw *h)
{
    return xtr_menu_measure_frame(h->frame, h->memory)
        ? (XtrMenuTextFault){0} : (XtrMenuTextFault){"unterminated FrontEnd text", h->frame->a[0]};
}

XtrMenuTextFault xtr_front_menu_line(const XtrFrontMenuDraw *h, XtrPreviewLine line)
{
    XtrCallbackState *f = h->frame;
    f->a[0] = line.text;
    if (line.centered) {
        const XtrMenuTextFault fault = measure(h);
        if (fault.reason) return fault;
    } else f->d[0] = line.column;
    f->d[1] = line.row;
    f->d[2] = line.style;
    return xtr_front_menu_text(h);
}

XtrMenuTextFault xtr_front_menu_credits(const XtrFrontMenuDraw *h)
{
    if (!xtr_menu_read16(h->memory, XTR_MENU_CREDIT_DELAY)) xtr_frontend_art_clear_text(h->art);
    return xtr_menu_credits_frame(h->frame, h->memory, glyph, h->art);
}

static uint8_t *input_map(XtrMenuMemory m)
{
    return m.span(m.context, XTR_BOOT_INPUT_MAP, XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS);
}

static uint8_t *selected_record(const XtrFrontMenuDraw *h)
{
    return input_map(h->memory) + XTR_CONTROL_BYTES * h->editor->player;
}

static void update_control_selection(const XtrFrontMenuDraw *h)
{
    const XtrMenuMemory m = h->memory;
    const unsigned player = h->editor->player;
    const uint32_t address = XTR_BOOT_INPUT_MAP + XTR_CONTROL_BYTES * player;
    xtr_menu_write16(m, SELECTED_PLAYER, (uint16_t)player);
    xtr_menu_write32(m, SELECTED_INPUT, address);
    xtr_menu_write8(m, KEYBOARD_ROW, xtr_menu_read8(m, address) >= XTR_CONTROL_KEYBOARD);
}

static XtrFrontMenuFault draw_control_bindings(const XtrFrontMenuDraw *h)
{
    static const uint32_t labels[] = {0x878041, 0x87804d, 0x878054, 0x878060, 0x87806d};
    const XtrMenuMemory m = h->memory;
    const uint8_t *record = selected_record(h);
    const XtrArtFault art = xtr_frontend_art_control_icon(h->art, xtr_editor_icon(record));
    if (art.reason || art.status != XTR_FILE_OK) return (XtrFrontMenuFault){.art = art};
    for (unsigned i = 0; i < XTR_CONTROL_ACTIONS; ++i) {
        const XtrPreviewLine line = {labels[i], 0, (uint16_t)(FIRST_BINDING_ROW + i), BINDING_LABEL_STYLE, false};
        const XtrMenuTextFault fault = xtr_front_menu_line(h, line);
        if (fault.reason) return (XtrFrontMenuFault){.text = fault};
    }
    if (record[0] == XTR_CONTROL_KEYBOARD) {
        for (unsigned i = 0; i < XTR_CONTROL_ACTIONS; ++i) {
            const unsigned key = record[4 + i];
            const uint16_t row = (uint16_t)(FIRST_BINDING_ROW + i);
            uint32_t label;
            if (!key) {
                if (h->editor->binding) continue;
                label = UNBOUND;
            } else {
                if (key >= XTR_CONTROL_KEYS) continue;
                const uint8_t name = xtr_menu_read8(m, KEY_LABELS + key);
                if (name < 0x80) {
                    xtr_frontend_art_glyph(h->art, name, BINDING_COL, row, BINDING_VALUE_STYLE);
                    continue;
                }
                if (name == 0xff) continue;
                label = xtr_menu_read32(m, LONG_KEY_NAMES + 4u * (254u - name));
            }
            const XtrMenuTextFault fault = xtr_front_menu_line(h, (XtrPreviewLine){label, BINDING_COL, row, BINDING_VALUE_STYLE, false});
            if (fault.reason) return (XtrFrontMenuFault){.text = fault};
        }
    } else {
        static const char *const labels[] = {
            "FIRE 1", "FIRE 2", "FIRE 3", "FIRE 4", "L SHOULDER", "R SHOULDER",
        };
        const uint32_t names = record[1] == XTR_PAD_CD32 ? 0x877ebc : 0x877ea4;
        for (unsigned b = 0; b < XTR_CONTROL_ASSIGNMENTS; ++b) {
            const uint8_t action = record[4 + b];
            if (!action) continue;
            const uint16_t row = action == 1 ? 9 : action == 2 ? 10 : action == 4 ? 11 : action == 8 ? 12 : 13;
            const bool shoulder = b >= 8 && (record[1] != XTR_PAD_CD32 || record[0] > XTR_CONTROL_KEYBOARD);
            if (shoulder || (b >= 4 && record[1] == XTR_PAD_FOUR_BUTTONS)) {
                h->frame->d[0] = BINDING_COL;
                h->frame->d[1] = row;
                h->frame->d[2] = BINDING_VALUE_STYLE;
                if (!xtr_menu_print_literal_frame(h->frame, m, labels[b - 4], glyph, h->art))
                    return (XtrFrontMenuFault){.text = {"unsupported gamepad button label", CONTROL_MENU}};
                continue;
            }
            const XtrPreviewLine line = {xtr_menu_read32(m, names + 4u * b), BINDING_COL, row, BINDING_VALUE_STYLE, false};
            const XtrMenuTextFault fault = xtr_front_menu_line(h, line);
            if (fault.reason) return (XtrFrontMenuFault){.text = fault};
        }
    }
    return (XtrFrontMenuFault){0};
}

static void low_word(XtrCallbackState *f, unsigned reg, uint16_t value)
{
    xtr_callback_word(&f->d[reg], value);
    xtr_callback_test(f, 16, value);
}

static void label_input(XtrCallbackState *f, XtrStyledText label)
{
    f->a[0] = label.text;
    f->d[2] = label.style;
    xtr_callback_test(f, 8, label.style);
}

XtrFrontMenuFault xtr_front_menu_rows(const XtrFrontMenuDraw *h)
{
    const XtrMenuMemory m = h->memory;
    XtrCallbackState *f = h->frame;
    f->a[1] = xtr_menu_read32(m, ACTIVE_MENU);
    if (f->a[1] == CONTROL_MENU) xtr_frontend_art_clear_text(h->art);
    XtrMenuLayout layout = xtr_menu_layout(m, f->a[1]);
    f->d[0] = layout.heading;
    xtr_callback_test(f, 32, layout.heading);
    XtrMenuTextFault fault;
    if (layout.heading) {
        label_input(f, xtr_menu_styled_text(m, layout.heading));
        fault = measure(h);
        if (fault.reason) return (XtrFrontMenuFault){.text = fault};
        f->d[1] = 9;
        fault = xtr_front_menu_text(h);
        if (fault.reason) return (XtrFrontMenuFault){.text = fault};
    }
    if (!layout.count) return (XtrFrontMenuFault){.text = {"FrontEnd menu has no rows", f->a[1]}};
    f->a[2] = layout.labels;
    f->a[3] = layout.values;
    low_word(f, 7, (uint16_t)xtr_callback_sum(f, 16, layout.count, 1, true));
    low_word(f, 0, layout.row);
    xtr_menu_write16(m, XTR_MENU_TEXT_ROW, layout.row);
    low_word(f, 1, layout.flags);
    if (layout.flags & 4) {
        f->d[0] = layout.count;
        xtr_menu_center_frame(f, m);
    }
    for (unsigned i = 0; i <= UINT16_MAX; ++i) {
        layout = xtr_menu_layout(m, f->a[1]);
        label_input(f, xtr_menu_styled_text(m, xtr_menu_read32(m, f->a[2])));
        f->a[2] += 4;
        xtr_menu_write8(m, XTR_MENU_LABEL_STYLE, (uint8_t)f->d[2]);
        low_word(f, 1, layout.flags);
        if (layout.flags & 1) {
            fault = measure(h);
            if (fault.reason) return (XtrFrontMenuFault){.text = fault};
        } else low_word(f, 0, layout.column);
        low_word(f, 1, xtr_menu_read16(m, XTR_MENU_TEXT_ROW));
        fault = xtr_front_menu_text(h);
        if (fault.reason) return (XtrFrontMenuFault){.text = fault};
        f->d[0] = f->a[3];
        xtr_callback_test(f, 32, f->d[0]);
        if (f->a[3]) {
            const uint32_t value = xtr_menu_read32(m, f->a[3]);
            f->a[3] += 4;
            f->d[0] = value;
            xtr_callback_test(f, 32, value);
            if (value && !(value & 0x80000000u)) {
                f->a[0] = value;
                low_word(f, 0, layout.value_column);
                low_word(f, 1, xtr_menu_read16(m, XTR_MENU_TEXT_ROW));
                const bool four_buttons = value == XTR_CONTROLS_CAPTION_TYPE &&
                                          selected_record(h)[1] == XTR_PAD_FOUR_BUTTONS;
                if (!four_buttons) {
                    h->call(m.context, value);
                    f->a[0] = xtr_menu_styled_text(m, f->a[0]).text;
                }
                f->d[2] = xtr_menu_read8(m, XTR_MENU_LABEL_STYLE);
                if (four_buttons) {
                    if (!xtr_menu_print_literal_frame(f, m, "GAMEPAD 4+2", glyph, h->art))
                        return (XtrFrontMenuFault){.text = {"unsupported controller type label", CONTROL_MENU}};
                } else {
                    fault = xtr_front_menu_text(h);
                    if (fault.reason) return (XtrFrontMenuFault){.text = fault};
                }
            }
        }
        const uint16_t row = (uint16_t)xtr_callback_sum(f, 16, xtr_menu_read16(m, XTR_MENU_TEXT_ROW), 1, false);
        xtr_menu_write16(m, XTR_MENU_TEXT_ROW, row);
        const uint16_t next = (uint16_t)(f->d[7] - 1u);
        xtr_callback_word(&f->d[7], next);
        if (next == 0xffffu) break;
        if (i == UINT16_MAX) return (XtrFrontMenuFault){.text = {"invalid FrontEnd menu row loop", f->a[1]}};
    }

    xtr_callback_compare(f, 32, xtr_menu_read32(m, ACTIVE_MENU), MAIN_MENU);
    if (f->z) {
        if (!xtr_frontend_art_buttons(h->art, xtr_menu_read16(m, MAIN_MENU + 0x16), 1))
            return (XtrFrontMenuFault){.text = {"unsupported FrontEnd button", MAIN_MENU}};
        xtr_callback_test(f, 32, 1);
    }
    if (xtr_menu_read32(m, ACTIVE_MENU) == CONTROL_MENU) return draw_control_bindings(h);
    return (XtrFrontMenuFault){0};
}

bool xtr_front_menu_controls(const XtrFrontMenuDraw *h, uint32_t entry)
{
    XtrCallbackState *f = h->frame;
    const XtrMenuMemory m = h->memory;
    const XtrControlEditor *editor = h->editor;
    const uint8_t *record = selected_record(h);
    switch (entry) {
    case XTR_CONTROLS_CAPTION_PLAYER: f->a[0] = 0x877fb5 + 3u * editor->player; return true;
    case XTR_CONTROLS_CAPTION_DEVICE: f->a[0] = 0x877fc1 + 12u * record[0]; return true;
    case XTR_CONTROLS_CAPTION_TYPE:
        f->a[0] = 0x877ffd + 14u * (record[1] <= XTR_PAD_CD32 ? record[1] : XTR_PAD_CD32);
        return true;
    case XTR_CONTROLS_CAPTION_THROTTLE: f->a[0] = 0x878027 + (record[2] ? 5u : 0u); return true;
    case XTR_CONTROLS_CAPTION_STEER: f->a[0] = 0x878031 + (record[3] ? 8u : 0u); return true;
    }
    const int16_t step = (int16_t)xtr_menu_read16(m, XTR_MENU_OPTION_STEP);
    uint8_t *map = input_map(m);
    switch (entry) {
    case XTR_CONTROLS_OPEN:
        if (!step) {
            *h->editor = (XtrControlEditor){0};
            update_control_selection(h);
            f->a[0] = CONTROL_MENU;
            h->call(m.context, XTR_MENU_OPEN_ENTRY);
        }
        break;
    case XTR_CONTROLS_PLAYER:
        xtr_editor_player(h->editor, step);
        update_control_selection(h);
        break;
    case XTR_CONTROLS_DEVICE:
        xtr_editor_device(h->editor, map, step, xtr_menu_read8(m, XTR_BOOT_PREFERENCES + 0x6a) != 0);
        update_control_selection(h);
        break;
    case XTR_CONTROLS_TYPE: xtr_editor_type(h->editor, map, step); break;
    case XTR_CONTROLS_THROTTLE: case XTR_CONTROLS_STEER:
        xtr_editor_flag(h->editor, map, entry == XTR_CONTROLS_THROTTLE ? 2 : 3, step);
        break;
    case XTR_CONTROLS_BIND:
        if (!step) xtr_editor_begin(h->editor, map);
        break;
    case XTR_CONTROLS_EXIT:
        if (!step) {
            xtr_frontend_art_clear_icon(h->art);
            f->a[0] = SETUP_MENU;
            h->call(m.context, XTR_MENU_OPEN_ENTRY);
        }
        break;
    default: return false;
    }
    return true;
}
