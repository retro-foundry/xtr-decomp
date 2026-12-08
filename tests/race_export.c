#include "race_export.h"

#include <stdlib.h>

int main(void)
{
    XtrCarResult round = {1000, 3, 456, 55, true};
    XtrDriverResult driver = xtr_export_driver_result(UINT32_MAX - 499, 1, round);
    if (driver.total != 500 || driver.stat_a != 3 || driver.stat_b != 456 ||
        driver.lap_record != 55 || driver.unfinished)
        return EXIT_FAILURE;
    round.finished = false;
    driver = xtr_export_driver_result(3000, 7, round);
    if (driver.total != 4000 || driver.unfinished != 7) return EXIT_FAILURE;

    const XtrResultGridSlot grid[] = {{3, false}, {1, true}, {7, false}, {6, true}, {2, false}};
    uint16_t order[5], deferred[5];
    if (xtr_finishers_first(grid, 5, order, deferred) != 2 ||
        order[0] != 3 || order[1] != 7 || order[2] != 2 || order[3] != 1 || order[4] != 6 ||
        deferred[0] != 1 || deferred[1] != 6)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
