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
    return EXIT_SUCCESS;
}
