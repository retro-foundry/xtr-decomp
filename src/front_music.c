#include "front_music.h"
#include "frontend_startup.h"
#include "menu_ram.h"
#include "race_sound_transport.h"

#include <string.h>

enum {
    PREFS = XTR_BOOT_PREFERENCES, AUDIO = PREFS + 0x10, NOTICE_CUE = PREFS + 0x11,
    CHOICE = PREFS + 0x12, RACE_MODULE = PREFS + 0x14, PREVIOUS = 0x86cf82,
    COUNT = XTR_CATALOG_BASE + XTR_CATALOG_MODULE_COUNT, CATALOGUE = XTR_CATALOG_BASE + XTR_CATALOG_MODULES,
    SUSPEND_MENU = 0x86c65a, RESET_INPUT = 0x86c674, RANDOM_BELOW = 0x87bfaa, ALLOCATION_ENTRY = 0x9fbe10,
};

static uint8_t *span(void *context, uint32_t address, uint32_t bytes)
{
    return xtr_storage_write_span(context, address, bytes);
}

XtrFrontMusicFault xtr_front_music_release(XtrCallbackState *f, const XtrFrontMusicHost *h)
{
    const XtrMenuMemory m = {h->storage, span};
    const uint32_t address = f->d[0] = xtr_menu_read32(m, XTR_MODULE_POINTER);
    xtr_callback_test(f, 32, address);
    if (!address) return (XtrFrontMusicFault){0};

    f->a[6] = XTR_FRONT_EXEC_BASE;
    const XtrFrontHeapStatus status = xtr_front_heap_release(h->heap, f, address, xtr_menu_read32(m, XTR_MODULE_LENGTH));
    if (status != XTR_FRONT_HEAP_OK) return (XtrFrontMusicFault){.heap = status, .address = f->pc};
    ++*h->allocation_calls;
    xtr_menu_write32(m, XTR_MODULE_POINTER, 0);
    xtr_menu_write32(m, XTR_MODULE_LENGTH, 0);
    xtr_callback_test(f, 32, 0);
    return (XtrFrontMusicFault){0};
}

XtrFrontMusicFault xtr_front_music_load(XtrCallbackState *f, const XtrFrontMusicHost *h)
{
    const XtrMenuMemory m = {h->storage, span};
    f->a[0] = PREFS;
    const uint8_t flags = xtr_menu_read8(m, AUDIO);
    const uint16_t previous = xtr_menu_read16(m, PREVIOUS), count = xtr_menu_read16(m, COUNT);
    uint16_t choice = xtr_menu_read16(m, CHOICE);
    f->z = !(flags & XTR_TRACKER_ENABLED);
    if (f->z) {
        xtr_menu_write32(m, RACE_MODULE, 0);
        h->call(h->context, SUSPEND_MENU);
        const XtrFrontMusicFault fault = xtr_front_music_release(f, h);
        if (fault.heap != XTR_FRONT_HEAP_OK) return fault;
        h->call(h->context, RESET_INPUT);
        return (XtrFrontMusicFault){0};
    }
    if (choice & 0x8000u) {
        /* Slot zero is not a race module. Avoid repeating the last track
           when the catalogue gives the random selector a choice. */
        if (count <= 2) choice = count ? (uint16_t)(count - 1) : 0;
        else {
            do {
                f->d[0] = count - 1u;
                h->call(h->context, RANDOM_BELOW);
                choice = (uint16_t)(f->d[0] + 1u);
            } while (choice == previous);
        }
    }
    xtr_callback_word(&f->d[1], choice);
    xtr_callback_compare(f, 16, choice, previous);
    if (!choice || choice >= count) {
        xtr_menu_write32(m, RACE_MODULE, 0);
        return (XtrFrontMusicFault){0};
    }
    if (choice == previous) {
        const uint32_t resident = xtr_menu_read32(m, XTR_MODULE_POINTER);
        if (resident) {
            xtr_menu_write32(m, RACE_MODULE, resident);
            return (XtrFrontMusicFault){0};
        }
    }

    xtr_menu_write16(m, PREVIOUS, choice);
    h->call(h->context, SUSPEND_MENU);
    const XtrFrontMusicFault released = xtr_front_music_release(f, h);
    if (released.heap != XTR_FRONT_HEAP_OK) return released;
    const uint32_t record = CATALOGUE + (uint32_t)choice * XTR_CATALOG_MODULE_BYTES;
    const uint8_t *name = m.span(m.context, record, XTR_MODULE_NAME_BYTES);
    char path[XTR_MODULE_PATH_BYTES] = "Modules/";
    memcpy(path + sizeof("Modules/") - 1, name, XTR_MODULE_NAME_BYTES);
    XtrAssetFile file = {0};
    XtrFileStatus status = xtr_asset_file_read(&h->roots, path, XTR_FILE_ASSET, &file);
    if (file.size > UINT32_MAX) status = XTR_FILE_BAD_SIZE;
    if (status != XTR_FILE_OK) {
        xtr_asset_file_destroy(&file);
        XtrFrontMusicFault fault = {.file = status, .address = XTR_FRONT_MUSIC_LOAD};
        memcpy(fault.path, path, sizeof path);
        return fault;
    }
    uint32_t address;
    const uint32_t size = (uint32_t)file.size;
    const XtrFrontHeapStatus allocated = xtr_front_heap_allocate_track(h->heap, m, XTR_COURSE_SAMPLES, size, &address);
    const bool staged = address && xtr_storage_load(h->storage, address, file.bytes, size);
    xtr_asset_file_destroy(&file);
    if (allocated != XTR_FRONT_HEAP_OK) return (XtrFrontMusicFault){.heap = allocated, .address = ALLOCATION_ENTRY};
    if (!staged) return (XtrFrontMusicFault){.reason = "could not stage the XTR race music module", .address = record};

    xtr_menu_write32(m, XTR_MODULE_POINTER, address);
    xtr_menu_write32(m, XTR_MODULE_LENGTH, size);
    xtr_menu_write8(m, NOTICE_CUE, xtr_menu_read8(m, record + XTR_MODULE_NAME_BYTES));
    h->call(h->context, RESET_INPUT);
    f->a[0] = PREFS;
    xtr_menu_write32(m, RACE_MODULE, address);
    xtr_callback_test(f, 32, address);
    return (XtrFrontMusicFault){0};
}
