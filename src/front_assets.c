#include "front_assets.h"
#include "menu_ram.h"

#include <stdlib.h>
#include <string.h>

enum {
    TRACKS = 0x88096c, TRACK_BYTES = 36, TRACK_LIMIT = (0x882d6c - TRACKS) / TRACK_BYTES,
    SOUNDS = 0x88400c, SOUND_BYTES = 32, SOUND_LIMIT = 32,
};

const char *xtr_front_asset_name(XtrMenuMemory m, uint32_t address, bool allow_empty, char name[XTR_FRONT_ASSET_NAME])
{
    for (unsigned i = 0; i < XTR_FRONT_ASSET_NAME; ++i) {
        const uint8_t byte = xtr_menu_read8(m, address + i);
        if (!byte && (i || allow_empty)) { name[i] = 0; return NULL; }
        if (byte < 0x20 || byte >= 0x7f) return "invalid FrontEnd file name";
        name[i] = (char)byte;
    }
    return "unterminated FrontEnd file name";
}

static void result(XtrCallbackState *f, uint32_t value)
{
    f->d[0] = value;
    xtr_callback_test(f, 32, value);
}

/* Directory hook $9fb1ba accepts ordinary tracks by the nibble of
 * their last byte before .Trk. The Death Match selector instead uses
 * the slave's original D-bit mask. The two extra courses below have
 * complete race routes but their original filenames aren't numeric.
 * Keep the stock filter for all other courses, including bonus tracks. */
typedef struct {
    char names[TRACK_LIMIT][TRACK_BYTES];
    unsigned count;
    bool sounds, deathmatch, overflow;
} Catalogue;

static bool catalogue_member(void *opaque, const char *name)
{
    Catalogue *c = opaque;
    const size_t n = strlen(name);
    const char *extension = c->sounds ? ".sfx" : ".trk";
    if (n < 5) return true;
    for (size_t i = 0; i < 4; ++i) {
        unsigned char ch = (unsigned char)name[n - 4 + i];
        if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch + ('a' - 'A'));
        if (ch != (unsigned char)extension[i]) return true;
    }
    if (!c->sounds) {
        const unsigned mask = c->deathmatch ? 0x44 : 0xf0;
        const unsigned expected = c->deathmatch ? 0x44 : 0x30;
        if (((unsigned char)name[n - 5] & mask) != expected &&
            (c->deathmatch || (strcmp(name, "Road_Circuit_S.Trk") && strcmp(name, "Skull_Army_10B.Trk"))))
            return true;
    }
    const unsigned limit = c->sounds ? SOUND_LIMIT : TRACK_LIMIT;
    const unsigned stride = c->sounds ? SOUND_BYTES : TRACK_BYTES;
    if (n >= stride || c->count >= limit) { c->overflow = true; return false; }
    memcpy(c->names[c->count++], name, n + 1);
    return true;
}

static int compare_name(const void *a, const void *b) { return strcmp(a, b); }

static XtrFrontAssetFault list_catalogue(XtrCallbackState *f, const XtrFrontAssetHost *h, bool sounds)
{
    const unsigned stride = sounds ? SOUND_BYTES : TRACK_BYTES;
    uint32_t dest = sounds ? SOUNDS : TRACKS;
    if (f->d[0] != stride || f->a[0] != dest)
        return (XtrFrontAssetFault){.reason = sounds ? "unexpected FrontEnd sound set table" :
                                            "unexpected XTR track catalogue table", .address = f->pc};
    const char *directory = sounds ? "Sounds" : "Tracks";
    Catalogue c = {.sounds = sounds, .deathmatch = (uint16_t)f->d[1] == 4};
    XtrFrontAssetFault fault = {.address = f->pc};
    fault.status = xtr_asset_visit_files(&h->roots, directory, catalogue_member, &c);
    if (c.overflow) {
        fault.reason = sounds ? "FrontEnd sound set table capacity" : "XTR track catalogue capacity";
        return fault;
    }
    if (fault.status != XTR_FILE_OK) {
        memcpy(fault.name, directory, strlen(directory) + 1);
        return fault;
    }
    qsort(c.names, c.count, sizeof c.names[0], compare_name);
    for (unsigned i = 0; i < c.count; ++i) {
        char *name = c.names[i];
        const size_t n = strlen(name);
        for (size_t j = 0; j < n; ++j) if (name[j] == '.') name[j] = 0;
        /* Leave the unused bytes in each host table slot unchanged. The
         * sound hook copies its terminator, the track hook stops before it. */
        if (!h->write(h->context, dest, (const uint8_t *)name, n + (sounds ? 1u : 0u)))
            return (XtrFrontAssetFault){.reason = sounds ? "unmapped FrontEnd sound set table" :
                                                       "unmapped XTR track catalogue", .address = dest};
        dest += stride;
    }
    if (c.count) f->x = 0;
    result(f, c.count);
    return (XtrFrontAssetFault){0};
}

static bool fixed_read(const char *name, uint32_t address, size_t size)
{
    static const struct { const char *name; uint32_t address, bytes; } files[] = {
        {".preferences", 0x8785f2, 106}, {".extendedprefs", 0x87865c, 106},
        {".scrprefs", 0x878730, 1024}, {".controls", 0x877eea, 56}, {".laptimes", 0x878b3c, 9728},
    };
    for (unsigned i = 0; i < sizeof files / sizeof *files; ++i)
        if (address == files[i].address && size == files[i].bytes && !strcmp(name, files[i].name)) return true;
    return false;
}

static XtrFrontAssetFault read_asset(XtrCallbackState *f, const XtrFrontAssetHost *h, bool size_only)
{
    XtrFrontAssetFault fault = {.address = f->a[0]};
    fault.reason = xtr_front_asset_name(h->memory, f->a[0], false, fault.name);
    if (fault.reason) return fault;
    XtrAssetFile file;
    fault.status = xtr_asset_file_read(&h->roots, fault.name,
        f->d[1] == 1 ? XTR_FILE_LEGACY_PACKED : XTR_FILE_LEGACY_RAW, &file);
    if (size_only && fault.status == XTR_FILE_ABSENT && !strncmp(fault.name, "Worlds/", 7) &&
        !strchr(fault.name + 7, '/')) {
        /* The no-preview caption is selected by a negative size. */
        result(f, UINT32_MAX);
        return (XtrFrontAssetFault){0};
    }
    if (fault.status != XTR_FILE_OK) return fault;
    if (size_only) {
        result(f, (uint32_t)file.size);
    } else {
        fault.address = f->a[1];
        if (!fixed_read(fault.name, f->a[1], file.size) && !xtr_front_heap_contains(h->heap, f->a[1], file.size))
            fault.reason = "FrontEnd read outside its allocation";
        else if (!h->write(h->context, f->a[1], file.bytes, file.size))
            fault.reason = "unmapped FrontEnd file destination";
        else result(f, 0);
    }
    xtr_asset_file_destroy(&file);
    return fault;
}

XtrFrontAssetFault xtr_front_asset_step(XtrCallbackState *f, const XtrFrontAssetHost *h)
{
    switch (f->pc) {
    case XTR_FRONT_LIST_TRACKS: return list_catalogue(f, h, false);
    case XTR_FRONT_LIST_SOUNDS: return list_catalogue(f, h, true);
    case XTR_FRONT_FILE_SIZE: case XTR_FRONT_FILE_READ:
        if (f->a[6] != XTR_RACING_LIBRARY)
            return (XtrFrontAssetFault){.reason = "invalid FrontEnd file service handle", .address = f->pc};
        return read_asset(f, h, f->pc == XTR_FRONT_FILE_SIZE);
    case XTR_FRONT_FILE_SIZE_DIRECT: case XTR_FRONT_FILE_READ_DIRECT:
        return read_asset(f, h, f->pc == XTR_FRONT_FILE_SIZE_DIRECT);
    default: return (XtrFrontAssetFault){.reason = "unknown XTR file service entry", .address = f->pc};
    }
}
