#include "course_service.h"
#include "menu_callback.h"

#include <string.h>

enum {
    ERROR = 0x35c, SETTINGS = 0x364, TILE_NAMES = 0x418, SOUND_NAME = 0x4f8,
    DESCRIPTOR = 0x518, TILE_MARGIN = 0x51c, MAX_NAME_BYTES = 96, FILE_RECORD_BYTES = 12,
};

static uint32_t allocate_fast(void *context, uint32_t bytes)
{
    const XtrCourseService *s = context;
    return s->allocate(s->context, bytes, XTR_COURSE_FAST);
}

static uint32_t allocate_samples(void *context, uint32_t bytes)
{
    const XtrCourseService *s = context;
    return s->allocate(s->context, bytes, XTR_COURSE_SAMPLES);
}

static uint8_t *course_memory(void *context, uint32_t address, uint32_t bytes)
{
    const XtrCourseService *s = context;
    return s->memory.span(s->memory.context, address, bytes);
}

static bool read_named(void *context, const char *path, XtrTrackAsset *asset)
{
    const XtrCourseService *s = context;
    return s->read(s->context, XTR_COURSE_NAMED_ASSET, path, asset);
}

static XtrTrackDecode decoder(XtrCourseService *s, uint32_t library, uint8_t *header)
{
    return (XtrTrackDecode){
        s, allocate_fast, course_memory, read_named,
        course_memory(s, xtr_menu_read32(s->memory, library + DESCRIPTOR), XTR_TRACK_DESCRIPTOR_BYTES), header,
        course_memory(s, library + TILE_NAMES, XTR_TRACK_TILES_NAME_BYTES),
        course_memory(s, library + SOUND_NAME, XTR_TRACK_SOUND_NAME_BYTES),
        xtr_menu_read32(s->memory, library + TILE_MARGIN),
    };
}

/* Keep the original temporary arena footprint even though the decoder
 * reads host file spans directly. Only owned chunks survive this call. */
static XtrCourseError decode_asset(XtrCallbackState *f, XtrCourseService *s, const char *path,
                                   XtrTrackDecode *decode, bool sound)
{
    XtrCourseError status = sound ? XTR_COURSE_RESOURCE_MISSING : XTR_COURSE_MISSING;
    XtrTrackAsset asset;
    if (!s->read(s->context, XTR_COURSE_MAIN_ASSET, path, &asset) || !asset.size || asset.size > UINT32_MAX)
        return status;
    const uint32_t bytes = (uint32_t)asset.size;
    const uint32_t buffer = s->allocate(s->context, bytes, sound ? XTR_COURSE_FAST : XTR_COURSE_REVERSE_FAST);
    const uint32_t record = buffer ? s->allocate(s->context, FILE_RECORD_BYTES, XTR_COURSE_FAST) : 0;
    if (record) status = sound ? xtr_load_track_sound(decode, asset, allocate_samples) : xtr_load_track_file(decode, asset);
    XtrCallbackState scratch = *f;
    if (buffer) s->release(s->context, &scratch, buffer, bytes);
    if (record) s->release(s->context, &scratch, record, FILE_RECORD_BYTES);
    return status;
}

typedef struct {
    const XtrCourseService *service;
    XtrCallbackState *frame;
} ReleaseCourse;

static void release_chunk(void *context, uint32_t address, uint32_t bytes)
{
    const ReleaseCourse *release = context;
    release->service->release(release->service->context, release->frame, address, bytes);
}

static void drop_course(XtrCallbackState *f, const XtrCourseService *s, uint32_t library, uint32_t descriptor)
{
    ReleaseCourse release = {s, f};
    xtr_release_track_chunks(s->memory.span(s->memory.context, descriptor, XTR_TRACK_DESCRIPTOR_BYTES),
                             xtr_menu_read32(s->memory, library + TILE_MARGIN), release_chunk, &release);
    release_chunk(&release, descriptor, XTR_TRACK_DESCRIPTOR_BYTES);
    xtr_menu_write32(s->memory, library + DESCRIPTOR, 0);
}

static XtrCourseFault resource_path(XtrMenuMemory m, uint32_t address, bool sound, char *path)
{
    memcpy(path, sound ? "Sounds/" : "Tracks/", 7);
    unsigned length = 0;
    if (address) {
        for (; length < MAX_NAME_BYTES; ++length) {
            const uint8_t c = xtr_menu_read8(m, address + length);
            if (!c) break;
            if (c < 0x20 || c >= 0x7f) return (XtrCourseFault){"invalid FrontEnd file name", address};
            path[7 + length] = (char)c;
        }
        if (length == MAX_NAME_BYTES) return (XtrCourseFault){"unterminated FrontEnd file name", address};
    }
    char *end = path + 7 + length;
    *end = 0;
    if (sound) {
        memcpy(end, ".Sfx", 5);
    } else if (length && (length < 4 || end[-4] != '.' || (end[-3] | 32) != 't' ||
                          (end[-2] | 32) != 'r' || (end[-1] | 32) != 'k')) {
        memcpy(end, ".trk", 5);
    }
    return (XtrCourseFault){0};
}

static void set_result(XtrCallbackState *f, uint32_t value)
{
    f->d[0] = value;
    xtr_callback_test(f, 32, value);
}

/* $9fba46: publish the descriptor while its authored tables are being
 * built. Clear the slot and free partial allocations if decode fails. */
static XtrCourseFault open_course(XtrCallbackState *f, XtrCourseService *s, uint32_t library)
{
    const XtrMenuMemory m = s->memory;
    xtr_menu_write32(m, library + ERROR, XTR_COURSE_OK);
    xtr_menu_write8(m, library + SOUND_NAME, 0);
    xtr_menu_write32(m, library + TILE_MARGIN, f->d[0] << 9);
    char path[7 + MAX_NAME_BYTES + 5];
    const XtrCourseFault fault = resource_path(m, f->a[0], false, path);
    if (fault.reason) return fault;
    if (!path[7]) {
        xtr_menu_write32(m, library + ERROR, XTR_COURSE_MISSING);
        set_result(f, 0);
        return (XtrCourseFault){0};
    }
    const uint32_t descriptor = allocate_fast(s, XTR_TRACK_DESCRIPTOR_BYTES);
    xtr_menu_write32(m, library + DESCRIPTOR, descriptor);
    if (!descriptor) {
        xtr_menu_write32(m, library + ERROR, XTR_COURSE_NO_MEMORY);
        set_result(f, 0);
        return (XtrCourseFault){0};
    }
    uint8_t header[XTR_TRACK_HEADER_BYTES] = {0};
    XtrTrackDecode decode = decoder(s, library, header);
    const XtrCourseError status = decode_asset(f, s, path, &decode, false);
    xtr_menu_write32(m, library + ERROR, status);
    if (status != XTR_COURSE_OK) drop_course(f, s, library, descriptor);
    set_result(f, status == XTR_COURSE_OK ? descriptor : 0);
    return (XtrCourseFault){0};
}

static XtrCourseFault load_sound(XtrCallbackState *f, XtrCourseService *s, uint32_t library)
{
    char path[7 + MAX_NAME_BYTES + 5];
    const XtrCourseFault fault = resource_path(s->memory, f->a[0], true, path);
    if (fault.reason) return fault;
    XtrTrackDecode decode = decoder(s, library, NULL);
    const XtrCourseError status = decode_asset(f, s, path, &decode, true);
    if (status != XTR_COURSE_OK) xtr_menu_write32(s->memory, library + ERROR, status);
    f->a[6] = XTR_EXEC_BASE;
    set_result(f, xtr_menu_read32(s->memory, library + ERROR) == XTR_COURSE_OK);
    return (XtrCourseFault){0};
}

XtrCourseFault xtr_course_relocate_tiles(const XtrCourseService *s, uint32_t library, bool *loaded)
{
    XtrCourseService service = *s;
    XtrTrackDecode decode = decoder(&service, library, NULL);
    const XtrTrackDecodeResult result = xtr_load_track_tiles(&decode);
    *loaded = result == XTR_TRACK_DECODED;
    if (result == XTR_TRACK_ALLOCATION_FAILED) xtr_menu_write32(s->memory, library + ERROR, XTR_COURSE_NO_MEMORY);
    if (result == XTR_TRACK_SHORT_READ)
        return (XtrCourseFault){"XTR course tile identifier exceeds its lookup table", XTR_COURSE_RELOCATE_TILES};
    return (XtrCourseFault){0};
}

XtrCourseFault xtr_course_service_step(XtrCallbackState *f, const XtrCourseService *s)
{
    XtrCourseService service = *s;
    const uint32_t library = f->a[6];
    XtrCourseFault fault = {0};
    switch (f->pc) {
    case XTR_COURSE_OPEN: case XTR_COURSE_LOAD_SOUND: case XTR_COURSE_LOAD_TILES: case XTR_COURSE_CLOSE:
        if (library != XTR_RACING_LIBRARY) return (XtrCourseFault){"invalid FrontEnd library handle", f->pc};
        break;
    default: break;
    }
    const XtrMenuMemory m = s->memory;
    switch (f->pc) {
    case XTR_COURSE_REGISTER:
        xtr_register_track_session(m.span(m.context, library + SETTINGS, 12), f->a[0], f->a[1], f->a[2]);
        xtr_callback_test(f, 32, f->a[2]);
        break;
    case XTR_COURSE_PREFERENCES: f->d[0] = xtr_menu_read32(m, XTR_RACING_LIBRARY + SETTINGS); break;
    case XTR_COURSE_OPEN: fault = open_course(f, &service, library); break;
    case XTR_COURSE_LOAD_SOUND: fault = load_sound(f, &service, library); break;
    case XTR_COURSE_LOAD_TILES: case XTR_COURSE_RELOCATE_TILES: {
        bool loaded;
        fault = xtr_course_relocate_tiles(s, library, &loaded);
        if (!fault.reason) f->d[0] = loaded;
        break;
    }
    case XTR_COURSE_CLOSE: case XTR_COURSE_RELEASE_DATA: {
        const uint32_t descriptor = xtr_menu_read32(m, library + DESCRIPTOR);
        set_result(f, descriptor);
        if (descriptor) {
            xtr_callback_compare(f, 32, f->a[0], descriptor);
            if (f->z) {
                drop_course(f, s, library, descriptor);
                xtr_callback_test(f, 32, 0);
            }
        }
        break;
    }
    default: return (XtrCourseFault){"unknown XTR course service entry", f->pc};
    }
    if (!fault.reason && (!s->faulted || !s->faulted(s->context))) xtr_menu_return(f, m);
    return fault;
}
