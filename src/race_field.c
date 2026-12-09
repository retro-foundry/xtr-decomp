#include "race_field.h"

bool xtr_race_publish_buffers(uint16_t queued, uint16_t drawing, XtrRaceRing *next)
{
    /* $91ce32: the just-drawn field is visible until the scheduler consumes
     * it. Both cursors then step backwards around their three banks. */
    if (queued >= 3 || drawing >= 3)
        return false;
    *next = (XtrRaceRing){queued, queued ? queued - 1 : 2, drawing ? drawing - 1 : 2};
    return true;
}

XtrFieldContinuation xtr_race_after_publication(bool done, bool display_pending, bool peer_pending)
{
    /* $91cc54: finish is examined after publication, even on the field
     * where quit or the result timer set the flag. */
    if (!done)
        return XTR_FIELD_WAIT;
    if (display_pending || peer_pending)
        return XTR_FIELD_LEGACY_FINISH;
    return XTR_FIELD_RETURN;
}

XtrCadenceAction xtr_race_cadence_tick(XtrRaceCadence *cadence, uint16_t cap, bool playing)
{
    /* $91dcee: signed elapsed comparison, then signal the foreground.
     * Even a busy display bumps the ready word once the cap is met. */
    if ((++cadence->elapsed ^ 0x8000u) < (cap ^ 0x8000u))
        return XTR_CADENCE_WAIT_CAP;
    ++cadence->ready;
    if (cadence->busy)
        return XTR_CADENCE_WAIT_DISPLAY;
    if (playing)
        ++cadence->frames;
    cadence->latched = cadence->shown;
    cadence->busy = 1;
    cadence->elapsed = 0;
    return XTR_CADENCE_LATCH;
}

XtrRaceNotice xtr_race_notice_tick(uint16_t *remaining)
{
    /* $91d174: show at eight, hide at zero in each sixteen-field period. */
    if (!*remaining)
        return XTR_NOTICE_HOLD;
    switch (--*remaining & 15u) {
    case 0: return XTR_NOTICE_HIDE;
    case 8: return XTR_NOTICE_SHOW;
    default: return XTR_NOTICE_HOLD;
    }
}

bool xtr_race_control_poll(uint16_t *remaining, uint16_t period)
{
    /* $91d210: the counter is signed only after its word decrement. */
    if (!(--*remaining & 0x8000u))
        return false;
    *remaining = period;
    return true;
}
