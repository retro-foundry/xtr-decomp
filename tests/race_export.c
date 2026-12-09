#include "race_export.h"
#include "race_ram.h"

#include <stdlib.h>

enum {
    BASE = 0x8d8000, SETTINGS = BASE + 0x100, ROSTER = BASE + 0x200,
    GRID = BASE + 0x400, SNAPSHOT = BASE + 0x500, SOURCE = 0x8df6e8,
    CARS = 0x8e16da, CAR_BYTES = 0xe2, DRIVER_BYTES = 0x22,
};

static uint8_t *test_memory(void *context, uint32_t address, uint32_t size)
{
    if (address < BASE || (uint64_t)address + size > BASE + 0x10000) abort();
    return (uint8_t *)context + (address - BASE);
}

static bool check_menu_records(void)
{
    uint8_t storage[0x10000] = {0};
    const XtrEffectMemory m = {.context = storage, .memory = test_memory};
    xtr_ram_write32(m, 0x8e1f60, SETTINGS);
    xtr_ram_write32(m, SETTINGS + 0x44, SNAPSHOT);
    xtr_ram_write32(m, SETTINGS + 0x50, ROSTER);
    xtr_ram_write32(m, SETTINGS + 0x58, GRID);
    xtr_ram_write16(m, 0x8e1420, 2);
    xtr_ram_write16(m, 0x8e1422, 4);
    xtr_ram_write16(m, SOURCE, 0x4001);
    xtr_ram_write16(m, SOURCE + 0x388, 0x4002);
    xtr_ram_write16(m, SNAPSHOT + 0x38a, 0xbaad);
    xtr_ram_write16(m, 0x8e1eda + 8, 0xbeef);
    const uint16_t ranks[] = {1, 3, 2, 4};
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t car = CARS + i * CAR_BYTES, driver = ROSTER + i * DRIVER_BYTES;
        xtr_ram_write16(m, car + 2, i < 2 ? (uint16_t)(i + 1) : 0);
        xtr_ram_write16(m, car + 0xaa, ranks[i]);
        xtr_ram_write16(m, car + 0xb2, i & 1u);
        xtr_ram_write16(m, car + 0x9c, 16);
        xtr_ram_write32(m, car + 0xa6, 1000 + i);
        xtr_ram_write32(m, car + 0xd0, 17);
        xtr_ram_write32(m, car + 0xd4, 18);
        xtr_ram_write32(m, driver + 8, 500);
        xtr_ram_write16(m, driver + 4, 1);
    }
    unsigned deferred;
    if (!xtr_publish_race_results(m, &deferred) || deferred != 1 ||
        xtr_ram_read8(m, SETTINGS + 0x42) != 0xff ||
        xtr_ram_read16(m, SNAPSHOT) != 0x4001 || xtr_ram_read16(m, SNAPSHOT + 0x388) != 0x4002 ||
        xtr_ram_read16(m, SNAPSHOT + 0x38a) != 0xbaad || xtr_ram_read16(m, 0x8e1eea) != 0 ||
        xtr_ram_read16(m, GRID + 8) != 0xbeef)
        return false;
    const uint16_t sorted[] = {2, 1, 3, 0}; /* An unfinished computer car keeps its rank. */
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t driver = ROSTER + i * DRIVER_BYTES;
        if (xtr_ram_read16(m, GRID + 2 * i) != sorted[i] ||
            xtr_ram_read16(m, 0x8e1eda + 2 * i) != sorted[i] ||
            xtr_ram_read32(m, driver + 8) != 1500 + i || xtr_ram_read16(m, driver + 4) != !(i & 1u) ||
            xtr_ram_read16(m, driver + 0xc) != 16 || xtr_ram_read32(m, driver + 0x1a) != 17 ||
            xtr_ram_read32(m, driver + 0x1e) != 18)
            return false;
    }
    xtr_ram_write16(m, 0x8e1420, 0);
    xtr_ram_write16(m, 0x8e1422, 1);
    xtr_ram_write16(m, CARS + 0xaa, 0);
    xtr_ram_write16(m, GRID - 2, 0xefef);
    return xtr_publish_race_results(m, &deferred) && deferred == 0 &&
           xtr_ram_read16(m, GRID - 2) == 0 && xtr_ram_read16(m, GRID) == 2;
}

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
    return check_menu_records() ? EXIT_SUCCESS : EXIT_FAILURE;
}
