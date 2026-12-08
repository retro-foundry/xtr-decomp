#include "race_results.h"

XtrResultsStep xtr_results_tick(uint16_t state, uint16_t countdown, uint32_t field, uint32_t start)
{
    if (!state)
        return (XtrResultsStep){XTR_RESULTS_UNCHANGED, countdown};
    if (!(state & 0x8000u)) {
        --countdown;
        return (XtrResultsStep){
            countdown & 0x8000u ? XTR_RESULTS_BEGIN : XTR_RESULTS_WAIT, countdown
        };
    }

    /* The post-finish notices alternate every 64 simulation fields. */
    const unsigned phase = (field - start) & 127u;
    return (XtrResultsStep){
        phase == 0 ? XTR_RESULTS_PRIMARY : phase == 64 ? XTR_RESULTS_ALTERNATE : XTR_RESULTS_UNCHANGED,
        countdown,
    };
}
