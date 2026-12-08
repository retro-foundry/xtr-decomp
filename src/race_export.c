#include "race_export.h"

XtrDriverResult xtr_export_driver_result(uint32_t previous_total, uint16_t unfinished, XtrCarResult car)
{
    return (XtrDriverResult){
        previous_total + car.elapsed, car.stat_a, car.stat_b, car.lap_record,
        car.finished ? 0 : unfinished,
    };
}

size_t xtr_finishers_first(const XtrResultGridSlot *grid, size_t count, uint16_t *order, uint16_t *deferred)
{
    /* Keep both groups in race order. Only unfinished human drivers
     * move behind the other results when there are computer opponents. */
    size_t written = 0, delayed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (grid[i].unfinished_human)
            deferred[delayed++] = grid[i].driver;
        else
            order[written++] = grid[i].driver;
    }
    for (size_t i = 0; i < delayed; ++i)
        order[written + i] = deferred[i];
    return delayed;
}
