#include "track_picker.h"

enum {
    SETTINGS = 0x8785f2, CURRENT_LIST = 0x878552, CHOSEN_TRACK = 0x87855a,
    DISPLAY = 0x876418, MEDIA_ENABLED = 0x87645e, LAST_KIND = 0x877c36,
    FILTER = 0x877c34, MENU_STATE = 0x876894, TRANSITION_REQUEST = 0x8768c7,
};

static uint8_t *at(XtrMenuMemory m, uint32_t addr, uint32_t bytes)
{
    return m.span(m.context, addr, bytes);
}

static uint16_t word(XtrMenuMemory m, uint32_t addr)
{
    const uint8_t *const p = at(m, addr, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(XtrMenuMemory m, uint32_t addr)
{
    return (uint32_t)word(m, addr) << 16 | word(m, addr + 2);
}

static void set_word(XtrMenuMemory m, uint32_t addr, uint16_t value)
{
    uint8_t *const p = at(m, addr, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(XtrMenuMemory m, uint32_t addr, uint32_t value)
{
    set_word(m, addr, (uint16_t)(value >> 16));
    set_word(m, addr + 2, (uint16_t)value);
}

XtrTrackCatalogueQuery xtr_track_picker_query(XtrMenuMemory m)
{
    const uint16_t kind = word(m, SETTINGS);
    if (kind != word(m, LAST_KIND) || *at(m, MEDIA_ENABLED, 1))
        set_word(m, XTR_PICKER_SELECTED, 0);
    set_word(m, LAST_KIND, kind);
    return (XtrTrackCatalogueQuery){kind, word(m, FILTER), *at(m, SETTINGS + 0x68, 1)};
}

void xtr_track_picker_loaded(XtrMenuMemory m, uint16_t count)
{
    set_word(m, XTR_PICKER_COUNT, count);
    if (!count) {
        *at(m, XTR_PREVIEW_CANCELLED, 1) = 0xff;
        *at(m, XTR_PICKER_DONE, 1) = 0xff;
    }
}

void xtr_track_picker_header(XtrPreviewDraw draw, void *context)
{
    draw(context, (XtrPreviewLine){0x877c39, 0, 2, 0, true});
    draw(context, (XtrPreviewLine){0x877c4e, 0, 28, 4, true});
    draw(context, (XtrPreviewLine){0x877ba4, 0, 29, 3, true});
    draw(context, (XtrPreviewLine){0x877c06, 0, 30, 2, true});
}

static uint32_t track_address(XtrMenuMemory m, uint16_t selected)
{
    const uint16_t offset = (uint16_t)(XTR_PICKER_ENTRY_BYTES * (uint32_t)selected);
    const uint32_t displacement = offset & 0x8000u ? (uint32_t)offset - 65536u : offset;
    return longword(m, CURRENT_LIST) + displacement;
}

void xtr_track_picker_name(XtrMenuMemory m, XtrPreviewDraw draw, void *context)
{
    draw(context, (XtrPreviewLine){0x877c8f, 0, 3, 0, false}); // Original clearing line.
    set_long(m, XTR_PREVIEW_COURSE, track_address(m, word(m, XTR_PICKER_SELECTED)));
    xtr_preview_course_title(m);
    draw(context, (XtrPreviewLine){XTR_PREVIEW_RECORD_NAME, 0, 3, 2, true});
}

void xtr_track_picker_activate(XtrMenuMemory m)
{
    *at(m, XTR_PICKER_DONE, 1) = 0;
    set_long(m, DISPLAY, 0xe854);
}

uint32_t xtr_track_picker_finish(XtrMenuMemory m)
{
    *at(m, TRANSITION_REQUEST, 1) = 0xff;
    set_word(m, MENU_STATE, 3);
    const uint16_t selected = word(m, XTR_PICKER_SELECTED);
    set_word(m, CHOSEN_TRACK, selected);
    const uint32_t course = track_address(m, selected);
    set_long(m, XTR_PREVIEW_COURSE, *at(m, XTR_PREVIEW_CANCELLED, 1) ? 0 : course);
    return course;
}

/* FrontEnd's control priority and 16-bit selection arithmetic at $8710ae.
 * The count is the original loaded catalogue count, not a UI constant. */
XtrTrackPickerAction xtr_track_picker_tick(XtrTrackPicker *picker)
{
    if (picker->cooldown)
        return XTR_PICKER_LOCKED;

    if (picker->primary & (1u << 10)) {
        picker->cooldown = 10;
        return XTR_PICKER_CANCEL;
    }
    if (picker->primary & (1u << 5))
        return XTR_PICKER_INFO;
    if (picker->primary & (1u << 4)) {
        picker->cooldown = 10;
        return XTR_PICKER_CONFIRM_PRIMARY;
    }

    const uint16_t last = (uint16_t)(picker->count - 1u);
    if (picker->primary & (1u << 2)) {
        picker->cooldown = 10;
        if (picker->selected) {
            --picker->selected;
            return XTR_PICKER_LEFT;
        }
        picker->selected = last;
        return XTR_PICKER_WRAP_LEFT;
    }
    if (picker->primary & (1u << 3)) {
        picker->cooldown = 10;
        /* Flip the sign bit to compare the original signed words in C
         * without an implementation-defined unsigned-to-signed cast. */
        if ((last ^ 0x8000u) > (picker->selected ^ 0x8000u)) {
            ++picker->selected;
            return XTR_PICKER_RIGHT;
        }
        picker->selected = 0;
        return XTR_PICKER_WRAP_RIGHT;
    }
    if (picker->secondary & (1u << 4)) {
        picker->cooldown = 10;
        return XTR_PICKER_CONFIRM_SECONDARY;
    }
    return XTR_PICKER_NONE;
}
