#include "race_buffers.h"
#include "menu_callback.h"
#include "race_heap.h"
#include "race_lifecycle.h"

enum { WORKSPACE = 0x8df1b4, WORK_FAST = 0x10000, WORK_LOW = 0x10002, TAIL_MARKER = 0xfade };

typedef struct {
    XtrRaceBuffers host;
    XtrFrontServiceFault fault;
} Registry;

static bool failed(XtrFrontServiceFault fault) { return fault.reason || fault.file != XTR_FILE_OK; }

static void restore_display_owner(XtrMenuMemory memory)
{
    /* Carry the ownership marker without re-enabling an Amiga display. */
    if (!(xtr_menu_read16(memory, XTR_RACE_DISPLAY_OWNER) & 0x8000u))
        xtr_menu_write16(memory, XTR_RACE_DISPLAY_OWNER, 1);
}

static uint32_t allocate(void *context, uint32_t bytes, uint32_t flags)
{
    Registry *r = context;
    const XtrRaceBuffers h = r->host;
    r->fault = xtr_front_service_alloc_race(h.services, h.frame, bytes, flags);
    if (failed(r->fault)) return 0;
    restore_display_owner(h.memory);
    return h.frame->d[0];
}

static bool release(void *context, uint32_t address, uint32_t bytes)
{
    Registry *r = context;
    const XtrRaceBuffers h = r->host;
    r->fault = xtr_front_service_release_race(h.services, h.frame, address, bytes);
    if (failed(r->fault)) return false;
    restore_display_owner(h.memory);
    return true;
}

static uint8_t *span(void *context, uint32_t address, uint32_t bytes)
{
    const Registry *r = context;
    const XtrMenuMemory m = r->host.memory;
    return m.span(m.context, address, bytes);
}

static XtrRaceHeap heap(Registry *r)
{
    return (XtrRaceHeap){span(r, XTR_RACE_REGISTRY, XTR_RACE_HEAP_BYTES),
                         span(r, XTR_RACE_REGISTRY_SUM, 4), r, allocate, release, span};
}

static XtrFrontServiceFault explain(const Registry *r, XtrRaceHeapResult result)
{
    if (failed(r->fault)) return r->fault;
    uint32_t address = result.address;
    const char *reason = NULL;
    switch (result.status) {
    case XTR_RACE_HEAP_OK: case XTR_RACE_HEAP_EMPTY: break;
    case XTR_RACE_HEAP_FULL: reason = "XTR Race allocation registry is full"; address = XTR_RACE_REGISTRY; break;
    case XTR_RACE_HEAP_NO_MEMORY: reason = "XTR Race allocation exhausted its pool"; break;
    case XTR_RACE_HEAP_BAD_ENTRY: reason = "invalid XTR Race allocation record"; break;
    case XTR_RACE_HEAP_GUARD: reason = "XTR Race allocation tail marker differs"; break;
    case XTR_RACE_HEAP_SUM: reason = "XTR Race allocation registry address sum differs"; address = XTR_RACE_REGISTRY_SUM; break;
    case XTR_RACE_HEAP_UNKNOWN: reason = "XTR Race released an unregistered buffer"; break;
    case XTR_RACE_HEAP_RELEASE_FAILED: reason = "XTR Race buffer release failed"; break;
    }
    return (XtrFrontServiceFault){.reason = reason, .address = address};
}

static XtrFrontServiceFault allocate_registered(XtrRaceBuffers h, uint32_t bytes, uint32_t flags, uint32_t *address)
{
    Registry r = {.host = h};
    XtrRaceHeap registry = heap(&r);
    const XtrRaceHeapResult result = xtr_race_heap_allocate(&registry, bytes, flags);
    const XtrFrontServiceFault fault = explain(&r, result);
    if (failed(fault)) return fault;
    XtrCallbackState *f = h.frame;
    xtr_callback_word(&f->d[7], (uint16_t)(XTR_RACE_HEAP_SLOTS - 1u - result.slot));
    f->a[0] = result.address + bytes - 2;
    f->x = xtr_menu_read32(h.memory, XTR_RACE_REGISTRY_SUM) < result.address;
    xtr_callback_test(f, 16, TAIL_MARKER);
    *address = result.address;
    return (XtrFrontServiceFault){0};
}

XtrFrontServiceFault xtr_race_buffer_release(XtrRaceBuffers h, uint32_t address)
{
    XtrCallbackState *f = h.frame;
    f->a[1] = address;
    const uint32_t sum = xtr_menu_read32(h.memory, XTR_RACE_REGISTRY_SUM);
    Registry r = {.host = h};
    XtrRaceHeap registry = heap(&r);
    const XtrRaceHeapResult result = xtr_race_heap_release(&registry, address);
    const XtrFrontServiceFault fault = explain(&r, result);
    if (failed(fault)) return fault;
    xtr_callback_word(&f->d[7], (uint16_t)(XTR_RACE_HEAP_SLOTS - 1u - result.slot));
    f->a[1] = address;
    f->x = sum < address;
    if (!address) f->a[0] = XTR_RACE_REGISTRY + 8 * result.slot;
    f->d[0] = address != 0;
    xtr_callback_test(f, 32, f->d[0]);
    return (XtrFrontServiceFault){0};
}

XtrFrontServiceFault xtr_race_buffer_drain(XtrRaceBuffers h)
{
    XtrCallbackState *f = h.frame;
    const uint32_t tail = xtr_menu_read32(h.memory, XTR_RACE_REGISTRY + XTR_RACE_HEAP_BYTES - 8);
    Registry r = {.host = h};
    XtrRaceHeap registry = heap(&r);
    f->x = false;
    const XtrFrontServiceFault fault = explain(&r, xtr_race_heap_release_all(&registry));
    if (failed(fault)) return fault;
    f->a[0] = XTR_RACE_REGISTRY + XTR_RACE_HEAP_BYTES;
    if (!tail) f->a[1] = 0;
    f->d[0] = tail != 0;
    f->d[7] |= 0xffffu;
    xtr_callback_test(f, 32, 0);
    return (XtrFrontServiceFault){0};
}

XtrFrontServiceFault xtr_race_buffer_work(XtrRaceBuffers h, uint32_t size, bool fast, uint32_t *address)
{
    /* Two extra bytes hold the original guard. The caller sees only its
       returned address and the allocator's carry-extend bit. */
    *address = 0;
    XtrCallbackState *f = h.frame;
    const XtrCallbackState saved = *f;
    const uint32_t flags = fast ? WORK_FAST : WORK_LOW;
    xtr_menu_write32(h.memory, XTR_RACE_DISPLAY_LIST_OR_FLAGS, flags);
    const XtrFrontServiceFault fault = allocate_registered(h, size + 2, flags, address);
    if (failed(fault)) return fault;
    const uint8_t extend = f->x;
    *f = saved;
    f->x = extend;
    f->d[0] = *address;
    xtr_callback_test(f, 32, *address);
    return (XtrFrontServiceFault){0};
}

XtrFrontServiceFault xtr_race_buffer_reserve_workspace(XtrRaceBuffers h, uint32_t size, uint32_t *address)
{
    const XtrFrontServiceFault fault = xtr_race_buffer_work(h, size, false, address);
    if (!failed(fault)) {
        xtr_menu_write32(h.memory, WORKSPACE, *address);
        xtr_callback_test(h.frame, 16, (uint16_t)*address);
    }
    return fault;
}

XtrFrontServiceFault xtr_race_buffer_release_workspace(XtrRaceBuffers h)
{
    return xtr_race_buffer_release(h, xtr_menu_read32(h.memory, WORKSPACE));
}

XtrFrontServiceFault xtr_race_buffer_step(XtrRaceBuffers h)
{
    uint32_t ignored;
    XtrFrontServiceFault fault;
    switch (h.frame->pc) {
    case XTR_RACE_BUFFER_ALLOCATE:
        fault = allocate_registered(h, h.frame->d[2], xtr_menu_read32(h.memory, XTR_RACE_DISPLAY_LIST_OR_FLAGS), &ignored);
        break;
    case XTR_RACE_BUFFER_RELEASE: fault = xtr_race_buffer_release(h, h.frame->a[1]); break;
    case XTR_RACE_BUFFER_DRAIN: fault = xtr_race_buffer_drain(h); break;
    default: return (XtrFrontServiceFault){.reason = "invalid XTR race buffer callback", .address = h.frame->pc};
    }
    if (!failed(fault)) xtr_menu_return(h.frame, h.memory);
    return fault;
}
