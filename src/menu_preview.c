#include "menu_preview.h"

#include <string.h>

enum {
    SETTINGS = 0x8785f2, DEATHMATCH = 4, DISPLAY = 0x876418,
    MENU_STATE = 0x876894, TRANSITION_REQUEST = 0x8768c7, PREVIEW_ACTIVE = 0x87645a,
    INPUT_COOLDOWN = 0x878b30, PRIMARY = 0x878b32, SECONDARY = 0x878b36,
    FIRE = 1 << 4, HELP = 1 << 5, CANCEL = 1 << 10,
    COURSE_RECORDS = 0x878b3c, RECORD_COUNT = 256, RECORD_BYTES = 0x26, RECORD_TIME = 0x24,
    RECORD_OWNER = 0x20, CURRENT_RECORD = 0x878560, HUNDREDTHS_PER_SECOND = 100, SECONDS_PER_MINUTE = 60,
    COURSE_NAME_BYTES = 32,
};

static const char skyline_name[] = "Skyline_1";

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

static uint32_t copy_name(XtrMenuMemory m, uint32_t to, uint32_t from, unsigned limit)
{
    for (unsigned i = 0; i < limit; ++i) {
        const uint8_t byte = *at(m, from + i, 1);
        *at(m, to++, 1) = byte;
        if (!byte) return to;
    }
    *at(m, to, 1) = 0;
    return to;
}

void xtr_preview_course_title(XtrMenuMemory m)
{
    const uint32_t end = copy_name(m, XTR_PREVIEW_RECORD_NAME, longword(m, XTR_PREVIEW_COURSE),
                                   COURSE_NAME_BYTES);
    // The title removes only the final 'D' (the Deathmatch track suffix).
    if (end >= XTR_PREVIEW_RECORD_NAME + 2 && *at(m, end - 2, 1) == 'D')
        *at(m, end - 2, 1) = 0;
}

void xtr_preview_world_name(XtrMenuMemory m)
{
    const uint32_t stem = XTR_PREVIEW_WORLD_NAME + 7; // After the authored "Worlds/" prefix.
    const uint32_t course = longword(m, XTR_PREVIEW_COURSE);
    uint32_t end = copy_name(m, stem, course, COURSE_NAME_BYTES);
    if (word(m, SETTINGS) == DEATHMATCH) {
        copy_name(m, stem, 0x877c1e, COURSE_NAME_BYTES);
        return;
    }
    if (!memcmp(at(m, course, sizeof skyline_name), skyline_name, sizeof skyline_name)) {
        static const char world[] = "Floating_City.raw";
        memcpy(at(m, stem, sizeof world), world, sizeof world);
        return;
    }
    // Search backward at most four bytes, including the terminator. If no
    // underscore is found the original appends at the post-copy cursor.
    for (unsigned i = 1; i <= 4; ++i) {
        if (*at(m, end - i, 1) == '_') {
            end -= i;
            break;
        }
    }
    copy_name(m, end, 0x877c2d, 4);
}

void xtr_preview_layout_name(XtrMenuMemory m)
{
    const uint32_t stem = XTR_PREVIEW_LAYOUT_NAME + 8; // Authored "Layouts/" prefix.
    const uint32_t end = copy_name(m, stem, longword(m, XTR_PREVIEW_COURSE), COURSE_NAME_BYTES);
    copy_name(m, end - 1, 0x877c2d, 4);
}

void xtr_preview_activate(XtrMenuMemory m, bool world_ready)
{
    *at(m, XTR_PREVIEW_WORLD_READY, 1) = world_ready ? 0xff : 0;
    *at(m, XTR_PREVIEW_FINISHED, 1) = 0;
    set_long(m, DISPLAY, 0xe854);
}

bool xtr_preview_open_course(XtrMenuMemory m, XtrPreviewOpen open, void *context)
{
    /* The CD path has no disk requester. Keep the two original opens and
     * publish the descriptor after each attempt, including zero on failure. */
    uint32_t descriptor = open(context, longword(m, XTR_PREVIEW_COURSE));
    set_long(m, XTR_PREVIEW_COURSE_DESCRIPTOR, descriptor);
    if (descriptor) return false;
    descriptor = open(context, longword(m, XTR_PREVIEW_COURSE));
    set_long(m, XTR_PREVIEW_COURSE_DESCRIPTOR, descriptor);
    if (!descriptor) *at(m, XTR_PREVIEW_CANCELLED, 1) = 0xff;
    return true;
}

void xtr_preview_leave(XtrMenuMemory m)
{
    *at(m, TRANSITION_REQUEST, 1) = 0xff;
    set_word(m, MENU_STATE, 3);
    set_long(m, DISPLAY, 0xa918);
    set_long(m, PREVIEW_ACTIVE, 0);
}

XtrPreviewAction xtr_preview_poll(XtrMenuMemory m)
{
    if (*at(m, XTR_PREVIEW_FINISHED, 1)) return XTR_PREVIEW_LEAVE;
    if (word(m, INPUT_COOLDOWN)) return XTR_PREVIEW_WAIT;
    const uint32_t controls = longword(m, PRIMARY);
    XtrPreviewAction action = XTR_PREVIEW_WAIT;
    if (controls & CANCEL) action = XTR_PREVIEW_CANCEL;
    else if (controls & HELP) action = XTR_PREVIEW_LAYOUT;
    else if ((controls & FIRE) || (longword(m, SECONDARY) & FIRE)) action = XTR_PREVIEW_START;

    if (action != XTR_PREVIEW_WAIT) xtr_menu_start_input_cooldown(m);
    if (action == XTR_PREVIEW_CANCEL)
        *at(m, XTR_PREVIEW_CANCELLED, 1) = 0xff;
    if (action == XTR_PREVIEW_CANCEL || action == XTR_PREVIEW_START)
        *at(m, XTR_PREVIEW_FINISHED, 1) = 0xff;
    return action;
}

unsigned xtr_preview_header(XtrMenuMemory m, XtrPreviewLine lines[2])
{
    xtr_preview_course_title(m);
    lines[0] = (XtrPreviewLine){XTR_PREVIEW_RECORD_NAME, 0, 2, 0, true};
    lines[1] = (XtrPreviewLine){0x877b77, 0, 3, 2, true};
    return 2;
}

unsigned xtr_preview_missing_graphics(XtrMenuMemory m, XtrPreviewLine lines[2])
{
    if (*at(m, XTR_PREVIEW_WORLD_READY, 1)) return 0;
    lines[0] = (XtrPreviewLine){0x877bc3, 0, 13, 2, true};
    lines[1] = (XtrPreviewLine){0x877bcc, 0, 14, 2, true};
    return 2;
}

unsigned xtr_preview_prompt(bool course_ready, XtrPreviewLine lines[3])
{
    if (!course_ready) {
        lines[0] = (XtrPreviewLine){0x877bdf, 0, 28, 2, true};
        lines[1] = (XtrPreviewLine){0x877bfb, 0, 29, 4, true};
        return 2;
    }
    lines[0] = (XtrPreviewLine){0x877b90, 0, 28, 4, true};
    lines[1] = (XtrPreviewLine){0x877ba4, 0, 29, 3, true};
    lines[2] = (XtrPreviewLine){0x877c06, 0, 30, 2, true};
    return 3;
}

static bool course_match(XtrMenuMemory m, uint32_t name, uint32_t record)
{
    for (unsigned i = 0; i < COURSE_NAME_BYTES; ++i) {
        const uint8_t byte = *at(m, name + i, 1);
        if (!byte) return true; // Original comparison ends at the selected name's NUL.
        if (byte != *at(m, record + i, 1)) return false;
    }
    return !*at(m, name + COURSE_NAME_BYTES, 1);
}

static uint32_t find_lap_record(XtrMenuMemory m)
{
    static const char old_skyline[] = "Floating_City_4";
    const uint32_t name = longword(m, XTR_PREVIEW_COURSE);
    const bool is_skyline = !memcmp(at(m, name, sizeof skyline_name), skyline_name, sizeof skyline_name);
    uint32_t record = COURSE_RECORDS, previous = 0;
    unsigned i = 0;
    for (; i < RECORD_COUNT; ++i, record += RECORD_BYTES) {
        if (!*at(m, record, 1) || course_match(m, name, record)) break;
        if (is_skyline && !memcmp(at(m, record, sizeof old_skyline), old_skyline, sizeof old_skyline))
            previous = record;
    }
    if (i == RECORD_COUNT || !*at(m, record, 1)) {
        if (previous) {
            // Carry the saved time and initials over from the course's former name.
            record = previous;
            memset(at(m, record, sizeof old_skyline), 0, sizeof old_skyline);
        } else {
            if (i == RECORD_COUNT) return name;
            set_word(m, record + RECORD_TIME, 12000);
            set_long(m, record + RECORD_OWNER, 0x58545200); // "XTR"
        }
        copy_name(m, record, name, COURSE_NAME_BYTES);
    }
    set_word(m, SETTINGS + 0x3c, word(m, record + RECORD_TIME));
    set_long(m, CURRENT_RECORD, record);
    return record;
}

static void lap_digits(XtrMenuMemory m, uint16_t value)
{
    // The original formatter emits five digits at $877db7 and the preview
    // prints only the last two from $877dba. The existing NUL is not replaced.
    static const unsigned divisors[] = {10000, 1000, 100, 10, 1};
    for (unsigned i = 0; i < sizeof(divisors) / sizeof(divisors[0]); ++i)
        *at(m, XTR_PREVIEW_TIME_TEXT - 3 + i, 1) = (uint8_t)('0' + (unsigned)value / divisors[i] % 10u);
}

bool xtr_preview_lap_record(XtrMenuMemory m, XtrPreviewRecord *record, XtrPreviewDraw draw, void *context)
{
    if (word(m, SETTINGS) == DEATHMATCH) return false;
    const uint32_t entry = find_lap_record(m);
    const uint16_t time = word(m, entry + RECORD_TIME);
    const unsigned seconds = time / HUNDREDTHS_PER_SECOND;
    *record = (XtrPreviewRecord){entry, (uint16_t)(seconds / SECONDS_PER_MINUTE),
                               (uint16_t)(seconds % SECONDS_PER_MINUTE),
                               (uint16_t)(time % HUNDREDTHS_PER_SECOND)};
    draw(context, (XtrPreviewLine){0x87849d, 5, 6, 2, false}); // Best Lap
    draw(context, (XtrPreviewLine){0x878494, 15, 6, 4, false}); // Time separators
    lap_digits(m, record->fraction);
    draw(context, (XtrPreviewLine){XTR_PREVIEW_TIME_TEXT, 21, 6, 0, false});
    lap_digits(m, record->seconds);
    draw(context, (XtrPreviewLine){XTR_PREVIEW_TIME_TEXT, 18, 6, 0, false});
    lap_digits(m, record->minutes);
    draw(context, (XtrPreviewLine){XTR_PREVIEW_TIME_TEXT, 15, 6, 0, false});
    draw(context, (XtrPreviewLine){entry + RECORD_OWNER, 24, 6, 3, false});
    return true;
}
