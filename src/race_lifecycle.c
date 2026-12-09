#include "race_lifecycle.h"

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
