#include "lap_record.h"

bool xtr_lap_is_faster(uint16_t candidate, uint16_t existing)
{
    /* Both the race and FrontEnd time tables compare signed words. */
    return (candidate ^ 0x8000u) < (existing ^ 0x8000u);
}

/* Race's lap-line record rule at $917816. The -2 tick adjustment comes
 * after the per-car comparison, but before the human race record check. */
XtrLapRecord xtr_lap_record(uint16_t elapsed, uint16_t personal_best,
                            uint16_t race_best, bool player_controlled)
{
    if (elapsed & 0x8000u)
        return (XtrLapRecord){XTR_LAP_UNTIMED, elapsed};
    if (!(personal_best & 0x8000u) && !xtr_lap_is_faster(elapsed, personal_best))
        return (XtrLapRecord){XTR_LAP_NO_RECORD, elapsed};

    const uint16_t recorded = (uint16_t)(elapsed - 2u);
    const bool race_record = player_controlled && xtr_lap_is_faster(recorded, race_best);
    return (XtrLapRecord){race_record ? XTR_LAP_RACE_BEST : XTR_LAP_PERSONAL_BEST, recorded};
}
