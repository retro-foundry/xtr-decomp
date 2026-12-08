#include "race_results.h"

#include <stdlib.h>

int main(void)
{
    XtrResultsStep step = xtr_results_tick(0, 200, 100, 200);
    if (step.action != XTR_RESULTS_UNCHANGED || step.countdown != 200) return EXIT_FAILURE;
    step = xtr_results_tick(1, 1, 300, 200);
    if (step.action != XTR_RESULTS_WAIT || step.countdown != 0) return EXIT_FAILURE;
    step = xtr_results_tick(1, 0, 301, 200);
    if (step.action != XTR_RESULTS_BEGIN || step.countdown != UINT16_MAX) return EXIT_FAILURE;
    if (xtr_results_tick(UINT16_MAX, 0, 365, 301).action != XTR_RESULTS_ALTERNATE ||
        xtr_results_tick(UINT16_MAX, 0, 429, 301).action != XTR_RESULTS_PRIMARY ||
        xtr_results_tick(UINT16_MAX, 0, 428, 301).action != XTR_RESULTS_UNCHANGED ||
        xtr_results_tick(UINT16_MAX, 0, 32, UINT32_MAX - 31).action != XTR_RESULTS_ALTERNATE)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
