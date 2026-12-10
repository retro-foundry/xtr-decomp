#include "race_export.h"
#include "race_ram.h"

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

/* $91923e: update the FrontEnd's live roster and grid before releasing
 * the course. Rank zero still writes the preceding word in solo runs. */
bool xtr_publish_race_results(XtrEffectMemory m, unsigned *deferred)
{
    enum {
        CARS = 0x8e16da, CAR_BYTES = 0xe2, DRIVER_BYTES = 0x22, MAX_CARS = 8,
        GRID = 0x8e1eda, UNFINISHED = 0x8e1eea,
    };
    const unsigned count = xtr_ram_read16(m, 0x8e1422);
    if (count > MAX_CARS) return false;
    *deferred = 0;
    const uint32_t settings = xtr_ram_read32(m, 0x8e1f60);
    xtr_ram_write8(m, settings + 0x42, 0xff);
    const uint32_t snapshot = xtr_ram_read32(m, settings + 0x44);
    for (unsigned offset = 0; offset < XTR_RACE_SCREEN_PROFILE_BYTES; offset += 2)
        xtr_ram_write16(m, snapshot + offset, xtr_ram_read16(m, XTR_RACE_SCREEN_PROFILES + offset));

    const uint32_t roster = xtr_ram_read32(m, settings + 0x50);
    const uint32_t grid = xtr_ram_read32(m, settings + 0x58);
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t car = CARS + i * CAR_BYTES, driver = roster + i * DRIVER_BYTES;
        const XtrCarResult round = {
            xtr_ram_read32(m, car + 0xa6), xtr_ram_read32(m, car + 0xd0), xtr_ram_read32(m, car + 0xd4),
            xtr_ram_read16(m, car + 0x9c), xtr_ram_read16(m, car + 0xb2) != 0,
        };
        const XtrDriverResult result = xtr_export_driver_result(
            xtr_ram_read32(m, driver + 8), xtr_ram_read16(m, driver + 4), round);
        xtr_ram_write32(m, driver + 8, result.total);
        xtr_ram_write16(m, driver + 0xc, result.lap_record);
        xtr_ram_write32(m, driver + 0x1a, result.stat_a);
        xtr_ram_write32(m, driver + 0x1e, result.stat_b);
        if (round.finished) xtr_ram_write16(m, driver + 4, result.unfinished);
        const uint16_t rank = (uint16_t)(xtr_ram_read16(m, car + 0xaa) - 1u);
        xtr_ram_write16(m, grid + 2 * xtr_ram_word_index(rank), (uint16_t)i);
    }
    if (xtr_ram_read16(m, 0x8e1420)) {
        XtrResultGridSlot slots[MAX_CARS];
        uint16_t order[MAX_CARS], delayed[MAX_CARS];
        for (unsigned i = 0; i < count; ++i) {
            const uint16_t driver = xtr_ram_read16(m, grid + i * 2u);
            const uint32_t car = CARS + xtr_ram_word_index((uint16_t)(driver * CAR_BYTES));
            slots[i] = (XtrResultGridSlot){driver, xtr_ram_read16(m, car + 2) != 0 && xtr_ram_read16(m, car + 0xb2) == 0};
        }
        const unsigned unfinished = (unsigned)xtr_finishers_first(slots, count, order, delayed);
        for (unsigned i = 0; i < unfinished; ++i)
            xtr_ram_write16(m, UNFINISHED + i * 2u, delayed[i]);
        for (unsigned i = 0; i < count; ++i)
            xtr_ram_write16(m, GRID + i * 2u, order[i]);
        if (unfinished)
            for (unsigned i = 0; i < MAX_CARS; ++i)
                xtr_ram_write16(m, grid + i * 2u, xtr_ram_read16(m, GRID + i * 2u));
        *deferred = unfinished;
    }
    return true;
}
