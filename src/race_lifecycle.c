#include "race_lifecycle.h"
#include "menu_callback.h"
#include "race_session.h"

bool xtr_race_enter(const XtrRaceLifecycle *race)
{
    /* $90fb24: a rejected course never takes display ownership. Once the
     * display is owned, every exit follows the same cleanup order. */
    void *context = race->context;
    if (!race->prepare_course(context))
        return false;
    race->enter_display(context);
    const uint32_t workspace = race->reserve_workspace(context, 100);
    if (!(uint16_t)workspace) {
        xtr_race_leave(race);
        return false;
    }
    race->arm_display(context);
    return true;
}

void xtr_race_leave(const XtrRaceLifecycle *race)
{
    /* $90fb6c: release the tracked workspace before draining the heap. */
    void *context = race->context;
    race->stop_sound(context);
    race->release_workspace(context);
    race->release_heap(context);
    race->leave_display(context);
}

static void restore_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    for (unsigned i = 0; i < 8; ++i) f->d[i] = xtr_menu_pop(f, m);
    for (unsigned i = 0; i < 7; ++i) f->a[i] = xtr_menu_pop(f, m);
    xtr_menu_return(f, m);
}

void xtr_race_lifecycle_start(XtrCallbackState *f, XtrMenuMemory m, const XtrRaceLifecycle *race)
{
    /* The cold Race image has its initial registers in an inline table. */
    for (unsigned i = 7; i-- > 0;) xtr_menu_push(f, m, f->a[i]);
    for (unsigned i = 8; i-- > 0;) xtr_menu_push(f, m, f->d[i]);
    xtr_menu_write32(m, 0x8df1b8, f->a[7]);
    uint32_t cursor = 0x8dce46;
    for (unsigned i = 0; i < 8; ++i, cursor += 4) f->d[i] = xtr_menu_read32(m, cursor);
    for (unsigned i = 0; i < 7; ++i, cursor += 4) f->a[i] = xtr_menu_read32(m, cursor);
    if (xtr_race_enter(race)) xtr_menu_call_then(f, m, XTR_RACE_SESSION_BEGIN, XTR_RACE_LIFECYCLE_RETURN);
    else restore_frame(f, m);
}

void xtr_race_lifecycle_return(XtrCallbackState *f, XtrMenuMemory m, const XtrRaceLifecycle *race)
{
    xtr_race_leave(race);
    restore_frame(f, m);
}

uint16_t xtr_race_display_handoff(uint16_t ownership, bool resume)
{
    /* $8dda60 releases positive ownership, $8ddb00 reacquires from zero.
     * A negative marker is left alone in both directions. SDL has no
     * raster interrupt, exception vector or DMA ownership to transfer. */
    if (resume)
        return ownership == 0 ? 1 : ownership;
    return ownership < 0x8000u ? 0 : ownership;
}

void xtr_race_legacy_plane_addresses(uint32_t base, uint32_t addresses[XTR_RACE_LEGACY_PLANES])
{
    /* $90fc22: the translated display lists still carry these offsets.
     * These are metadata, not bitplane allocation or conversion. */
    for (unsigned i = 0; i < XTR_RACE_LEGACY_PLANES; ++i)
        addresses[i] = base + i * XTR_RACE_LEGACY_PLANE_BYTES;
}
