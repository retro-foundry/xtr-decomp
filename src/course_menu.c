#include "course_menu.h"
#include "menu_callback.h"
#include "track_picker.h"

enum {
    SETTINGS = 0x8785f2, RACING_LIBRARY = 0x8785d0, LINK = 0x87863c,
    LAYOUT_READY = 0x877b76, PRIMARY = 0x878b32, SECONDARY = 0x878b36,
    RESET_INPUT = 0x86c674, LIST_TRACKS = 0x9fb1ba,
};

static void show_layout(const XtrCourseMenuHost *h)
{
    xtr_preview_layout_name(h->memory);
    xtr_menu_write8(h->memory, LAYOUT_READY,
        h->preview(h->context, true, XTR_PREVIEW_LAYOUT_NAME) ? 0xff : 0);
}

static void print_record(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    XtrPreviewRecord lap;
    if (xtr_preview_lap_record(h->memory, &lap, h->text, h->context)) {
        f->a[4] = lap.record;
        f->d[4] = lap.minutes;
    } else {
        f->a[0] = SETTINGS;
        xtr_callback_test(f, 16, 0);
    }
}

typedef struct {
    XtrCallbackState *frame;
    const XtrCourseMenuHost *host;
} PreviewOpen;

static uint32_t open_course(void *context, uint32_t course)
{
    const PreviewOpen *open = context;
    XtrCallbackState *f = open->frame;
    const XtrCourseMenuHost *h = open->host;
    f->a[0] = course;
    f->d[0] = 10;
    f->d[1] = 0;
    f->a[6] = xtr_menu_read32(h->memory, RACING_LIBRARY);
    h->call(h->context, f->a[6] - 0x1e);
    return f->d[0];
}

/* $870932: publish the indexed preview before loading the course
 * descriptor. The world picture and descriptor can succeed separately. */
static void open_preview(XtrCallbackState *f, const XtrCourseMenuHost *h, bool *awaiting)
{
    const XtrMenuMemory m = h->memory;
    xtr_preview_world_name(m);
    if (xtr_menu_read8(m, LINK)) {
        h->call(h->context, 0x86d6fe);
        h->call(h->context, 0x86d8c4);
    }
    h->background(h->context, false);
    *awaiting |= (xtr_menu_read32(m, PRIMARY) & 16u) != 0;
    const bool world = h->preview(h->context, false, XTR_PREVIEW_WORLD_NAME);
    h->call(h->context, RESET_INPUT);
    XtrPreviewLine lines[2];
    for (unsigned i = 0, count = xtr_preview_header(m, lines); i < count; ++i) h->text(h->context, lines[i]);
    print_record(f, h);
    xtr_preview_activate(m, world);
    for (unsigned i = 0, count = xtr_preview_missing_graphics(m, lines); i < count; ++i)
        h->text(h->context, lines[i]);
    PreviewOpen open = {f, h};
    /* The settled CD path tests the media flag when the open is retried. */
    if (xtr_preview_open_course(m, open_course, &open)) xtr_callback_test(f, 8, 0);
    h->call(h->context, RESET_INPUT);
}

static void close_preview(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    xtr_preview_leave(h->memory);
    xtr_callback_test(f, 32, 0);
    h->call(h->context, RESET_INPUT);
}

static void poll_preview(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    const XtrMenuMemory m = h->memory;
    if (xtr_menu_read8(m, XTR_PREVIEW_FINISHED)) {
        close_preview(f, h);
        return;
    }
    const uint32_t descriptor = xtr_menu_read32(m, XTR_PREVIEW_COURSE_DESCRIPTOR);
    XtrPreviewLine lines[3];
    for (unsigned i = 0, count = xtr_preview_prompt(descriptor != 0, lines); i < count; ++i)
        h->text(h->context, lines[i]);
    const XtrPreviewAction action = xtr_preview_poll(m);
    if (action == XTR_PREVIEW_CANCEL) {
        if (descriptor) {
            f->a[0] = descriptor;
            f->a[6] = xtr_menu_read32(m, RACING_LIBRARY);
            h->call(h->context, f->a[6] - 0x24);
        }
        h->call(h->context, RESET_INPUT);
    } else if (action == XTR_PREVIEW_LAYOUT) {
        show_layout(h);
    }
    f->d[0] = descriptor ? 0 : 1;
    xtr_callback_test(f, 32, f->d[0]);
}

static XtrCourseMenuFault redraw_picker(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    xtr_track_picker_name(h->memory, h->text, h->context);
    if (!h->glyph(h->context, '<', 3, 3, 2) || !h->glyph(h->context, '>', 28, 3, 2))
        return (XtrCourseMenuFault){"invalid track picker arrow", XTR_PICKER_SELECTED};
    print_record(f, h);
    return (XtrCourseMenuFault){0};
}

static XtrCourseMenuFault open_picker(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    const XtrMenuMemory m = h->memory;
    const XtrTrackCatalogueQuery query = xtr_track_picker_query(m);
    f->d[0] = XTR_PICKER_ENTRY_BYTES;
    f->d[1] = query.kind;
    f->d[2] = query.rule;
    f->d[3] = query.filter;
    f->a[0] = XTR_PICKER_CATALOGUE;
    f->a[1] = XTR_PICKER_CATALOGUE_SCRATCH;
    h->call(h->context, LIST_TRACKS);
    const uint16_t count = (uint16_t)f->d[0];
    xtr_track_picker_loaded(m, count);
    if (!count) {
        h->call(h->context, RESET_INPUT);
        return (XtrCourseMenuFault){0};
    }
    h->background(h->context, true);
    h->call(h->context, RESET_INPUT);
    xtr_track_picker_header(h->text, h->context);
    const XtrCourseMenuFault fault = redraw_picker(f, h);
    if (!fault.reason) {
        xtr_track_picker_activate(m);
        xtr_callback_test(f, 32, 0xe854);
    }
    return fault;
}

static void close_picker(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    xtr_track_picker_finish(h->memory);
    f->a[0] = SETTINGS;
    if (xtr_menu_read8(h->memory, LINK)) h->call(h->context, 0x86e12c);
    close_preview(f, h);
}

/* $8710ae: retain both input lanes, wrapping arithmetic, and the
 * original cooldown before drawing the new selection's name and lap. */
static XtrCourseMenuFault poll_picker(XtrCallbackState *f, const XtrCourseMenuHost *h)
{
    const XtrMenuMemory m = h->memory;
    XtrTrackPicker picker = {
        xtr_menu_read16(m, XTR_PICKER_SELECTED), xtr_menu_read16(m, XTR_PICKER_COUNT),
        xtr_menu_read16(m, XTR_PICKER_INPUT_COOLDOWN), xtr_menu_read32(m, PRIMARY), xtr_menu_read32(m, SECONDARY),
    };
    const uint16_t old_selection = picker.selected;
    xtr_callback_test(f, 16, picker.cooldown);
    const XtrTrackPickerAction action = xtr_track_picker_tick(&picker);
    if (action == XTR_PICKER_LOCKED) return (XtrCourseMenuFault){0};
    f->d[0] = picker.primary;
    xtr_callback_test(f, 32, f->d[0]);
    if (action == XTR_PICKER_INFO) {
        f->z = 0;
        show_layout(h);
        return (XtrCourseMenuFault){0};
    }
    if (action == XTR_PICKER_NONE || action == XTR_PICKER_CONFIRM_SECONDARY) {
        f->d[0] = picker.secondary;
        xtr_callback_test(f, 32, f->d[0]);
        if (action == XTR_PICKER_NONE) {
            f->z = 1;
            return (XtrCourseMenuFault){0};
        }
    }
    xtr_menu_write16(m, XTR_PICKER_INPUT_COOLDOWN, picker.cooldown);
    xtr_callback_test(f, 16, picker.cooldown);
    if (action == XTR_PICKER_CANCEL) xtr_menu_write8(m, XTR_PREVIEW_CANCELLED, 0xff);
    if (action == XTR_PICKER_CANCEL || action == XTR_PICKER_CONFIRM_PRIMARY || action == XTR_PICKER_CONFIRM_SECONDARY) {
        xtr_menu_write8(m, XTR_PICKER_DONE, 0xff);
        return (XtrCourseMenuFault){0};
    }
    if (action == XTR_PICKER_WRAP_LEFT || action == XTR_PICKER_RIGHT || action == XTR_PICKER_WRAP_RIGHT) {
        const uint16_t last = (uint16_t)xtr_callback_sum(f, 16, picker.count, 1, true);
        xtr_callback_word(&f->d[0], last);
        if (action != XTR_PICKER_WRAP_LEFT) xtr_callback_compare(f, 16, last, old_selection);
    }
    if (action == XTR_PICKER_LEFT) xtr_callback_sum(f, 16, old_selection, 1, true);
    else if (action == XTR_PICKER_RIGHT) xtr_callback_sum(f, 16, old_selection, 1, false);
    else xtr_callback_test(f, 16, picker.selected);
    xtr_menu_write16(m, XTR_PICKER_SELECTED, picker.selected);
    return redraw_picker(f, h);
}

XtrCourseMenuFault xtr_course_menu_step(XtrCallbackState *f, const XtrCourseMenuHost *h, bool *awaiting)
{
    XtrCourseMenuFault fault = {0};
    switch (f->pc) {
    case XTR_COURSE_PREVIEW_BEGIN:
        open_preview(f, h, awaiting);
        f->pc = XTR_COURSE_PREVIEW_WAIT;
        return fault;
    case XTR_COURSE_PREVIEW_WAIT:
        poll_preview(f, h);
        if (!xtr_menu_read8(h->memory, XTR_PREVIEW_FINISHED)) return fault;
        close_preview(f, h);
        break;
    case 0x870932: open_preview(f, h, awaiting); break;
    case 0x870a2a: close_preview(f, h); break;
    case 0x870a6e: poll_preview(f, h); break;
    case 0x870ee6: fault = open_picker(f, h); break;
    case 0x871018: close_picker(f, h); break;
    case 0x87109e:
        if (xtr_menu_read8(h->memory, XTR_PICKER_DONE)) close_picker(f, h);
        else fault = poll_picker(f, h);
        break;
    case 0x8710ae: fault = poll_picker(f, h); break;
    case 0x87118c: fault = redraw_picker(f, h); break;
    case 0x871216: print_record(f, h); break;
    default: return (XtrCourseMenuFault){"unknown XTR course menu entry", f->pc};
    }
    if (!fault.reason) xtr_menu_return(f, h->memory);
    return fault;
}
