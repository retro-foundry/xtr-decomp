#include "native_menu_race.h"
#include "course_service.h"
#include "frontend_startup.h"
#include "menu_callback.h"
#include "menu_flow.h"
#include "menu_present.h"
#include "race_program.h"

enum {
    PREFS = XTR_BOOT_PREFERENCES, COURSE = PREFS + 0x38, STATUS = PREFS + 0x60,
    DISPLAY_BUFFER = 0x876408, DISPLAY_MODE = 0x876418,
    MENU_BASE = 0xa918, MENU_MESSAGE = 0xcd74, SHARED_LIBRARY = 0x8785d0, DEVICE_TOKEN = 0xdff000,
    DISPLAY_SUSPEND = 0x86c65a, INPUT_RESET = 0x86c674, LOW_MEMORY_EXIT = 0x86c64c,
    COURSE_ALLOCATOR = 0x86d3f8, COURSE_DEALLOCATOR = 0x86d4f6,
    SOUND_SET = 0x876a7e, SOUND_NAMES = 0x88400c, SOUND_NAME_BYTES = 32,
    CANCELLED = 0x87856a, FIRE_LATCH = 0x877a52, CONFIRMED = 0x877a51,
};

static void invoke(const XtrNativeMenuRace *h, uint32_t entry) { h->call(h->memory.context, entry); }

static void racing_service(const XtrNativeMenuRace *h, uint32_t offset)
{
    h->frame->a[6] = xtr_menu_read32(h->memory, SHARED_LIBRARY);
    invoke(h, h->frame->a[6] - offset);
}

static void allocator(const XtrNativeMenuRace *h, uint32_t offset)
{
    h->frame->a[6] = xtr_menu_read32(h->memory, 4);
    invoke(h, h->frame->a[6] - offset);
}

static void clear_keys(XtrCallbackState *f, XtrMenuMemory m)
{
    for (uint32_t address = 0x876272; address <= 0x876276; address += 2)
        xtr_menu_write16(m, address, 0);
    xtr_callback_test(f, 16, 0);
}

bool xtr_native_menu_race_service(const XtrNativeMenuRace *h, XtrMenuRaceOperation operation)
{
    const XtrMenuMemory m = h->memory;
    XtrCallbackState *f = h->frame;
    switch (operation) {
    case XTR_MENU_REGISTER_COURSE: {
        f->a[0] = PREFS;
        f->a[1] = COURSE_ALLOCATOR;
        f->a[2] = COURSE_DEALLOCATOR;
        xtr_menu_write16(m, STATUS, 0);
        racing_service(h, 0x42);
        f->a[6] = DEVICE_TOKEN;
        f->a[0] = PREFS;
        const uint32_t course = xtr_menu_read32(m, COURSE);
        xtr_callback_test(f, 32, course);
        return course != 0;
    }
    case XTR_MENU_LOAD_RACE_MODULE:
        h->load_module(m.context);
        break;
    case XTR_MENU_RELEASE_DISPLAY:
        invoke(h, DISPLAY_SUSPEND);
        f->d[0] = XTR_MENU_PIXELS;
        f->a[1] = xtr_menu_read32(m, DISPLAY_BUFFER);
        allocator(h, 0xd2);
        break;
    case XTR_MENU_MARK_RACE_PENDING:
        f->a[0] = PREFS;
        xtr_menu_write16(m, STATUS, 3);
        xtr_callback_test(f, 16, 3);
        break;
    case XTR_MENU_RESET_RACE_INPUT:
        xtr_callback_test(f, 8, 0); /* No removable-media request in the bundled build. */
        f->a[6] = DEVICE_TOKEN;
        clear_keys(f, m);
        break;
    case XTR_MENU_RELEASE_COURSE: {
        f->a[0] = PREFS;
        const uint32_t course = xtr_menu_read32(m, COURSE);
        xtr_callback_test(f, 32, course);
        if (course) {
            f->a[0] = course;
            racing_service(h, 0x24);
        }
        break;
    }
    case XTR_MENU_ALLOCATE_DISPLAY:
        f->d[0] = XTR_MENU_PIXELS;
        f->d[1] = 0x10002;
        allocator(h, 0xc6);
        xtr_menu_write32(m, DISPLAY_BUFFER, f->d[0]);
        xtr_callback_test(f, 32, f->d[0]);
        return f->d[0] != 0;
    case XTR_MENU_RESTORE_DISPLAY:
        invoke(h, INPUT_RESET);
        break;
    case XTR_MENU_RACE_REPORTED_ERROR: {
        f->a[0] = PREFS;
        const uint16_t status = xtr_menu_read16(m, STATUS);
        xtr_callback_test(f, 16, status);
        return status != 0;
    }
    case XTR_MENU_NOTIFY_LINK_ERROR:
        /* Retain the original menu notice, not the serial link transport. */
        if (xtr_menu_read8(m, PREFS + 0x4a)) invoke(h, 0x876142);
        break;
    }
    return true;
}

static bool phase(void *context, XtrMenuRaceOperation operation)
{
    return xtr_native_menu_race_service(context, operation);
}

void xtr_native_menu_race_load_sound(const XtrNativeMenuRace *h)
{
    XtrCallbackState *f = h->frame;
    f->d[0] = (uint32_t)xtr_menu_read16(h->memory, SOUND_SET) * SOUND_NAME_BYTES;
    f->a[0] = SOUND_NAMES + (uint32_t)(int32_t)(int16_t)f->d[0];
    racing_service(h, 0x5a);
    f->d[1] = 0x87856c;
    f->d[2] = f->d[3] = 0;
    xtr_callback_test(f, 32, 0);
}

static void start_prepared(const XtrNativeMenuRace *h)
{
    /* RunSeg skips the displaced sound-release call on return. */
    xtr_menu_call_then(h->frame, h->memory, XTR_RACE_RUNSEG_ENTER, XTR_MENU_RACE_RESUME - 4);
}

static void show_error(const XtrNativeMenuRace *h)
{
    const XtrMenuMemory m = h->memory;
    XtrCallbackState *f = h->frame;
    xtr_menu_write32(m, DISPLAY_MODE, MENU_BASE);
    invoke(h, DISPLAY_SUSPEND);
    f->a[0] = xtr_menu_read32(m, 0x8765da);
    f->a[1] = xtr_menu_read32(m, DISPLAY_BUFFER);
    racing_service(h, 0x4e);
    invoke(h, INPUT_RESET);
    invoke(h, 0x87b6e2);
    xtr_menu_write32(m, DISPLAY_MODE, MENU_MESSAGE);
    static const struct { uint32_t text; uint16_t row, style; } lines[] = {
        {0x878588, 12, 2}, {0x8785a2, 14, 4},
    };
    for (unsigned i = 0; i < 2; ++i) {
        f->a[0] = lines[i].text;
        invoke(h, 0x87b546);
        f->d[1] = lines[i].row;
        xtr_callback_word(&f->d[2], lines[i].style);
        invoke(h, 0x87b570);
    }
    xtr_menu_write8(m, FIRE_LATCH, 0xff);
    xtr_menu_write8(m, CONFIRMED, 0);
    f->pc = XTR_MENU_RACE_ERROR_WAIT;
}

bool xtr_native_menu_race_step(const XtrNativeMenuRace *h)
{
    const XtrMenuMemory m = h->memory;
    XtrCallbackState *f = h->frame;
    switch (f->pc) {
    case XTR_MENU_RACE_PREPARE: {
        XtrNativeMenuRace phase_host = *h;
        if (xtr_menu_prepare_race(phase, &phase_host)) start_prepared(h);
        else xtr_menu_return(f, m);
        break;
    }
    case XTR_MENU_RACE_START: start_prepared(h); break;
    case XTR_MENU_RACE_RESUME: {
        XtrNativeMenuRace phase_host = *h;
        switch (xtr_menu_restore_after_race(phase, &phase_host)) {
        case XTR_MENU_RACE_RETURNED: xtr_menu_return(f, m); break;
        case XTR_MENU_RACE_ERROR_NOTICE: xtr_menu_call_then(f, m, XTR_MENU_RACE_ERROR_SHOW, XTR_MENU_RACE_ERROR_RETURN); break;
        case XTR_MENU_RACE_NO_DISPLAY: f->pc = LOW_MEMORY_EXIT; break;
        }
        break;
    }
    case XTR_MENU_RACE_ERROR_RETURN: xtr_menu_return(f, m); break;
    case XTR_MENU_RACE_ERROR_SHOW: show_error(h); break;
    case XTR_MENU_RACE_ERROR_WAIT:
        invoke(h, XTR_RESULTS_FIRE_ENTRY);
        if (xtr_menu_read8(m, CONFIRMED)) {
            xtr_menu_write32(m, DISPLAY_MODE, MENU_BASE);
            xtr_menu_write8(m, CANCELLED, 0xff);
            xtr_menu_return(f, m);
        }
        break;
    case XTR_MENU_RACE_CLEAR_KEYS:
        clear_keys(f, m);
        xtr_menu_return(f, m);
        break;
    default: return false;
    }
    return true;
}
