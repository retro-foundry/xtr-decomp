#include "race_field.h"

#include <stdlib.h>

int main(void)
{
    for (uint16_t queued = 0; queued <= 3; ++queued)
        for (uint16_t drawing = 0; drawing <= 3; ++drawing) {
            XtrRaceRing ring = {9, 9, 9};
            const bool valid = xtr_race_publish_buffers(queued, drawing, &ring);
            if (valid != (queued < 3 && drawing < 3))
                return EXIT_FAILURE;
            if (valid && (ring.shown != queued || ring.queued != (queued + 2) % 3 ||
                          ring.drawing != (drawing + 2) % 3))
                return EXIT_FAILURE;
            if (!valid && (ring.shown != 9 || ring.queued != 9 || ring.drawing != 9))
                return EXIT_FAILURE;
        }
    if (xtr_race_after_publication(false, true, true) != XTR_FIELD_WAIT ||
        xtr_race_after_publication(true, false, false) != XTR_FIELD_RETURN ||
        xtr_race_after_publication(true, true, false) != XTR_FIELD_LEGACY_FINISH ||
        xtr_race_after_publication(true, false, true) != XTR_FIELD_LEGACY_FINISH)
        return EXIT_FAILURE;
    XtrRaceCadence cadence = {.busy = 1, .frames = 40, .shown = 2, .latched = 1};
    if (xtr_race_cadence_tick(&cadence, 2, true) != XTR_CADENCE_WAIT_CAP || cadence.ready ||
        xtr_race_cadence_tick(&cadence, 2, true) != XTR_CADENCE_WAIT_DISPLAY || cadence.ready != 1 ||
        cadence.elapsed != 2 || cadence.latched != 1 || cadence.frames != 40)
        return EXIT_FAILURE;
    cadence.busy = 0;
    if (xtr_race_cadence_tick(&cadence, 2, true) != XTR_CADENCE_LATCH || cadence.ready != 2 ||
        cadence.elapsed || !cadence.busy || cadence.latched != 2 || cadence.frames != 41)
        return EXIT_FAILURE;
    cadence.busy = 0;
    cadence.ready = UINT16_MAX;
    cadence.elapsed = UINT16_MAX;
    if (xtr_race_cadence_tick(&cadence, 0, false) != XTR_CADENCE_LATCH ||
        cadence.ready || cadence.frames != 41)
        return EXIT_FAILURE;
    uint16_t notice = 10, poll = 1;
    if (xtr_race_notice_tick(&notice) != XTR_NOTICE_HOLD || notice != 9 ||
        xtr_race_notice_tick(&notice) != XTR_NOTICE_SHOW || notice != 8 ||
        xtr_race_control_poll(&poll, 3) || poll || !xtr_race_control_poll(&poll, 3) || poll != 3)
        return EXIT_FAILURE;
    notice = 1;
    if (xtr_race_notice_tick(&notice) != XTR_NOTICE_HIDE || notice ||
        xtr_race_notice_tick(&notice) != XTR_NOTICE_HOLD || notice)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
