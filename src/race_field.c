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
