#include "lap_record.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    CHECK(xtr_lap_record(0xffff, 0xffff, 3000, true).decision == XTR_LAP_UNTIMED);
    CHECK(xtr_lap_record(1000, 1000, 3000, true).decision == XTR_LAP_NO_RECORD);
    CHECK(xtr_lap_record(1001, 1000, 3000, true).decision == XTR_LAP_NO_RECORD);

    XtrLapRecord lap = xtr_lap_record(1000, 0xffff, 1000, true);
    CHECK(lap.decision == XTR_LAP_RACE_BEST && lap.recorded_ticks == 998);
    lap = xtr_lap_record(1000, 0xffff, 998, true);
    CHECK(lap.decision == XTR_LAP_PERSONAL_BEST && lap.recorded_ticks == 998);
    lap = xtr_lap_record(1000, 0xffff, 3000, false);
    CHECK(lap.decision == XTR_LAP_PERSONAL_BEST && lap.recorded_ticks == 998);
    lap = xtr_lap_record(2000, 1999, 3000, true);
    CHECK(lap.decision == XTR_LAP_NO_RECORD); /* Correction is after this comparison. */

    CHECK(xtr_lap_is_faster(0xffff, 0) && !xtr_lap_is_faster(0, 0xffff));
    CHECK(xtr_lap_is_faster(1234, 2345) && !xtr_lap_is_faster(1234, 1234));
    return EXIT_SUCCESS;
}
