#include "frontend_services.h"
#include "frontend_startup.h"
#include "menu_ram.h"

#include <stdio.h>
#include <string.h>

static void random_seed(XtrFrontServices *s, uint32_t seed)
{
    s->random[0] = seed;
    for (unsigned i = 1; i < XTR_FRONT_RANDOM_WORDS; ++i) {
        const uint32_t previous = s->random[i - 1];
        s->random[i] = UINT32_C(1812433253) * (previous ^ (previous >> 30)) + i;
    }
    s->random_index = XTR_FRONT_RANDOM_WORDS;
}

/* MT19937 with the same single-word seed expansion as the previous host.
 * This provides SDL entropy words, not the game's own $87bfaa RNG. */
static uint16_t random_word(XtrFrontServices *s)
{
    if (s->random_index == XTR_FRONT_RANDOM_WORDS) {
        uint32_t *w = s->random;
        const unsigned n = XTR_FRONT_RANDOM_WORDS;
        for (unsigned i = 0; i < n; ++i) {
            const uint32_t y = (w[i] & UINT32_C(0x80000000)) | (w[(i + 1) % n] & UINT32_C(0x7fffffff));
            w[i] = w[(i + 397) % n] ^ (y >> 1) ^ ((y & 1u) ? UINT32_C(0x9908b0df) : 0);
        }
        s->random_index = 0;
    }
    uint32_t y = s->random[s->random_index++];
    y ^= y >> 11;
    y ^= (y << 7) & UINT32_C(0x9d2c5680);
    y ^= (y << 15) & UINT32_C(0xefc60000);
    y ^= y >> 18;
    return (uint16_t)y;
}

bool xtr_front_services_open(XtrFrontServices *s, XtrFrontServiceMemory m, XtrAssetRoots roots,
                             const uint16_t *entropy, size_t count, uint32_t seed)
{
    *s = (XtrFrontServices){.memory = m, .roots = roots, .entropy = entropy, .entropy_count = count};
    if (!count) random_seed(s, seed);
    /* A vector token for the lifted callbacks. No system library is loaded. */
    xtr_menu_write32(m.data, 4, XTR_FRONT_EXEC_BASE);
    return xtr_front_heap_init(&s->heap);
}

void xtr_front_services_close(XtrFrontServices *s)
{
    xtr_front_heap_destroy(&s->heap);
}

XtrFrontServiceFault xtr_front_service_entropy(XtrFrontServices *s, uint16_t *out)
{
    if (!s->entropy_count) *out = random_word(s);
    else if (s->entropy_read < s->entropy_count) *out = s->entropy[s->entropy_read++];
    else return (XtrFrontServiceFault){.reason = "more FrontEnd entropy reads than the original witness",
                                      .address = XTR_FRONT_ENTROPY};
    return (XtrFrontServiceFault){0};
}

static XtrFrontServiceFault error(const char *message, uint32_t address)
{
    return (XtrFrontServiceFault){.reason = message, .address = address};
}

XtrFrontServiceFault xtr_front_service_heap_fault(XtrFrontHeapStatus status, uint32_t address)
{
    switch (status) {
    case XTR_FRONT_HEAP_OK: return (XtrFrontServiceFault){0};
    case XTR_FRONT_HEAP_NO_MEMORY: return (XtrFrontServiceFault){.address = address, .file = XTR_FILE_NO_MEMORY};
    case XTR_FRONT_HEAP_UNSUPPORTED_FLAGS: return error("unsupported FrontEnd allocation flags", address);
    case XTR_FRONT_HEAP_EXHAUSTED: return error("native FrontEnd arena exhausted", address);
    case XTR_FRONT_HEAP_BAD_RELEASE: return error("FrontEnd released an unknown allocation", address);
    case XTR_FRONT_HEAP_NO_FAST_IMAGE: return error("XTR Race return has no reserved fast allocation", address);
    }
    return error("Unknown XTR heap status", address);
}

XtrFrontServiceFault xtr_front_service_alloc_track(XtrFrontServices *s, uint32_t size, XtrCoursePool pool, uint32_t *out)
{
    return xtr_front_service_heap_fault(xtr_front_heap_allocate_track(&s->heap, s->memory.data, pool, size, out), 0x9fbe10);
}

static XtrFrontServiceFault allocate(XtrFrontServices *s, XtrCallbackState *f, bool recoverable)
{
    return xtr_front_service_heap_fault(xtr_front_heap_allocate(&s->heap, s->memory.data, f, recoverable), f->pc);
}

XtrFrontServiceFault xtr_front_service_alloc_race(XtrFrontServices *s, XtrCallbackState *f, uint32_t size, uint32_t flags)
{
    f->a[6] = XTR_FRONT_EXEC_BASE;
    f->d[0] = size;
    f->d[1] = flags;
    const XtrFrontServiceFault fault = allocate(s, f, true);
    if (!fault.reason && fault.file == XTR_FILE_OK) ++s->calls;
    return fault;
}

XtrFrontServiceFault xtr_front_service_release_track(XtrFrontServices *s, XtrCallbackState *f, uint32_t address, uint32_t size)
{
    return xtr_front_service_heap_fault(xtr_front_heap_release(&s->heap, f, address, size), f->pc);
}

XtrFrontServiceFault xtr_front_service_release_race(XtrFrontServices *s, XtrCallbackState *f, uint32_t address, uint32_t size)
{
    f->a[6] = XTR_FRONT_EXEC_BASE;
    const XtrFrontServiceFault fault = xtr_front_service_release_track(s, f, address, size);
    if (!fault.reason && fault.file == XTR_FILE_OK) ++s->calls;
    return fault;
}

static void result(XtrCallbackState *f, uint32_t value)
{
    f->d[0] = value;
    xtr_callback_test(f, 32, value);
}

bool xtr_front_service_call(XtrFrontServices *s, XtrCallbackState *f, XtrFrontServiceFault *fault)
{
    const XtrMenuMemory m = s->memory.data;
    *fault = (XtrFrontServiceFault){0};
    switch (f->pc) {
    case XTR_FRONT_ENTROPY: {
        uint16_t word;
        *fault = xtr_front_service_entropy(s, &word);
        if (!fault->reason) {
            xtr_callback_word(&f->d[1], word);
            xtr_callback_test(f, 16, word);
            f->pc += 6;
            ++s->calls;
        }
        return true;
    }
    case XTR_FRONT_OPEN_TAKEOVER:
        result(f, 0); /* No Takeover.library in the bundled startup. */
        break;
    case XTR_FRONT_OPEN_LIBRARY: {
        if (f->d[0]) { *fault = error("unrecognized FrontEnd library request", f->pc); break; }
        char name[XTR_FRONT_ASSET_NAME];
        const char *invalid = xtr_front_asset_name(m, f->a[1], false, name);
        if (invalid) *fault = error(invalid, f->a[1]);
        else if (strcmp(name, "XTremeRacing.library")) *fault = error("unrecognized FrontEnd library request", f->pc);
        else result(f, XTR_RACING_LIBRARY);
        break;
    }
    case XTR_FRONT_ALLOCATE:
    case XTR_FRONT_FREE:
        if (f->a[6] != XTR_FRONT_EXEC_BASE) *fault = error("invalid FrontEnd allocator handle", f->pc);
        else if (f->pc == XTR_FRONT_ALLOCATE) *fault = allocate(s, f, false);
        else *fault = xtr_front_service_release_track(s, f, f->a[1], f->d[0]);
        break;
    case XTR_FRONT_AVAILABLE:
        if (f->a[6] != XTR_FRONT_EXEC_BASE || f->d[1] != 0x20004)
            *fault = error("unsupported XTR available-memory query", f->pc);
        else result(f, xtr_front_heap_largest_fast(&s->heap));
        break;
    case XTR_FRONT_LIST_SOUNDS: case XTR_FRONT_LIST_TRACKS:
    case XTR_FRONT_FILE_SIZE: case XTR_FRONT_FILE_READ:
    case XTR_FRONT_FILE_SIZE_DIRECT: case XTR_FRONT_FILE_READ_DIRECT: {
        const XtrFrontAssetHost host = {s->roots, m, &s->heap, m.context, s->memory.write};
        const XtrFrontAssetFault asset = xtr_front_asset_step(f, &host);
        *fault = (XtrFrontServiceFault){.reason = asset.reason, .address = asset.address, .file = asset.status};
        memcpy(fault->name, asset.name, sizeof fault->name);
        break;
    }
    default:
        return false;
    }
    if (!fault->reason && fault->file == XTR_FILE_OK) {
        f->pc = s->memory.read32(m.context, f->a[7]);
        f->a[7] += 4;
        ++s->calls;
    }
    return true;
}

XtrFileStatus xtr_front_service_read_setting(const XtrFrontServices *s, const char *name, uint8_t *dest, uint32_t size)
{
    return xtr_asset_read_setting(&s->roots, name, dest, size);
}

bool xtr_front_service_write_setting(const XtrFrontServices *s, const char *name, const uint8_t *bytes, uint32_t size)
{
    if (xtr_asset_write_setting(&s->roots, name, bytes, size) == XTR_FILE_OK) return true;
    fprintf(stderr, "Could not write XTR %s\n", name);
    return false;
}

bool xtr_front_service_save_lap_times(const XtrFrontServices *s)
{
    enum { LAP_TIMES_SIZE = 0x2600 };
    if (!s->roots.save || !*s->roots.save) return true;
    const XtrMenuMemory m = s->memory.data;
    return xtr_front_service_write_setting(s, ".laptimes", m.span(m.context, XTR_BOOT_LAP_RECORDS, LAP_TIMES_SIZE),
                                           LAP_TIMES_SIZE);
}
