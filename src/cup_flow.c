#include "cup_flow.h"

uint32_t xtr_cup_record_offset(uint16_t cup)
{
    return (uint32_t)cup * 0x2f2u;
}

bool xtr_cup_advance(XtrCupCursor *cursor)
{
    if (--cursor->remaining == 0)
        return false;
    cursor->course += 0x24u;
    ++cursor->round;
    return true;
}

XtrCupIntro xtr_cup_intro(uint16_t course_kind, uint16_t preset,
                         bool unrestricted, const XtrCupScore roster[XTR_CUP_FIELD_SIZE])
{
    if (course_kind != 1)
        return XTR_CUP_PREVIEW;
    if (!preset)
        return XTR_CUP_SKIP_COURSE;
    if (unrestricted)
        return XTR_CUP_BONUS_INTRO;
    /* A computer driver's streak does not admit a player to the bonus course. */
    for (unsigned i = 0; i < XTR_CUP_FIELD_SIZE; ++i)
        if (roster[i].human && !roster[i].has_lost)
            return XTR_CUP_BONUS_INTRO;
    return XTR_CUP_SKIP_COURSE;
}

XtrCupStart xtr_cup_after_preview(bool cancelled, bool linked)
{
    if (cancelled)
        return XTR_CUP_CANCEL;
    return linked ? XTR_CUP_START : XTR_CUP_RESEED;
}

bool xtr_cup_qualified(uint16_t course_kind, bool unrestricted,
                       const bool humans[XTR_CUP_QUALIFYING_PLACES])
{
    return unrestricted || course_kind == 1 || xtr_cup_best_human(humans) < XTR_CUP_QUALIFYING_PLACES;
}

bool xtr_cup_score(XtrCupScore *driver, unsigned position, uint16_t points, uint32_t adjustment)
{
    if (position != 0)
        driver->has_lost = true;
    if (driver->human && driver->unfinished)
        return false;
    driver->points += points;
    driver->rank_adjustment += adjustment;
    return true;
}

unsigned xtr_cup_best_human(const bool humans[XTR_CUP_QUALIFYING_PLACES])
{
    for (unsigned i = 0; i < XTR_CUP_QUALIFYING_PLACES; ++i)
        if (humans[i])
            return i;
    return XTR_CUP_QUALIFYING_PLACES;
}
