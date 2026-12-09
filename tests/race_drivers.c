#include "race_drivers.h"
#include "race_ram.h"

#include <stdio.h>
#include <stdlib.h>

enum { BASE = 0x8e0000, CONTROLS = 0x912c1e, CAR = 0x8e16da, AI = CAR + 0xe2, GATE = 0x8e2500 };
static uint8_t ram[0x40000];

static uint8_t *span(void *context, uint32_t address, uint32_t bytes)
{
    (void)context;
    const uint32_t offset = address - BASE;
    if (offset >= sizeof ram || bytes > sizeof ram - offset) abort();
    return ram + offset;
}

static void expect(bool condition, const char *name)
{
    if (!condition) {
        fprintf(stderr, "Race driver case %s differs\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const XtrEffectMemory m = {.memory = span};
    XtrRaceDriverStats trace = {0};
    xtr_ram_write16(m, 0x8e1422, 2);
    xtr_ram_write16(m, 0x8e1418, 1);
    xtr_ram_write16(m, 0x8e141c, 1);
    xtr_ram_write16(m, 0x903b1a, UINT16_MAX);
    xtr_ram_write16(m, 0x8e1fa0, 2);
    xtr_ram_write32(m, 0x8e1fc2, GATE);
    xtr_ram_write16(m, 0x8e153a, 1);
    xtr_ram_write8(m, CONTROLS, 0xa5);

    const uint16_t gates[] = {100, 100, 100, 120, 0, 0, 0, 0, 200, 200, 216, 240, 2, 3, 0, 12};
    for (unsigned i = 0; i < sizeof gates / sizeof *gates; ++i)
        xtr_ram_write16(m, GATE + 2 * i, gates[i]);
    xtr_ram_write16(m, AI + 0x6c, 198);
    xtr_ram_write16(m, AI + 0x70, 200);
    xtr_ram_write16(m, AI + 0xc4, 2);
    xtr_ram_write16(m, AI + 0xc6, 120);
    xtr_ram_write16(m, AI + 0xc8, 24);
    xtr_ram_write16(m, AI + 0xca, UINT16_MAX);
    xtr_ram_write16(m, AI + 0xcc, 3);
    xtr_ram_write16(m, AI + 0xce, 1);
    xtr_ram_write16(m, AI + 0x4e, 0x400);
    xtr_ram_write32(m, AI + 0xba, GATE + 0x80);
    xtr_ram_write8(m, GATE + 0x80 + 16, 7);

    xtr_race_drivers_update(m, 0x11223304, &trace);
    expect(xtr_ram_read8(m, CONTROLS + 1) == 4 && xtr_ram_read8(m, CONTROLS) == 0xa5 &&
           xtr_ram_read16(m, 0x8e153a) == 0 && trace.gate_advances == 0, "physical input on a skipped AI field");
    xtr_race_drivers_update(m, 8, &trace);
    expect(xtr_ram_read8(m, CONTROLS + 1) == 8 && (xtr_ram_read8(m, CONTROLS) & 0x11u) == 17 &&
           xtr_ram_read16(m, 0x8e153a) == 1 && xtr_ram_read16(m, AI + 0xbe) == 1 &&
           xtr_ram_read16(m, AI + 0xc0) == 206 && xtr_ram_read16(m, AI + 0xc2) == 215 &&
           xtr_ram_read16(m, AI + 0xcc) == 250 && xtr_ram_read16(m, AI + 0x20) == 7 &&
           xtr_ram_read16(m, AI + 0x2c) == 7 && xtr_ram_read32(m, 0x91cd88) == UINT32_C(0x32f9c999) &&
           trace.gate_advances == 1 && trace.items == 1, "AI gate, item deck, and drive output");

    xtr_ram_write16(m, 0x8e1414, 1);
    xtr_ram_write16(m, 0x8e1416, 1);
    xtr_ram_write16(m, 0x8e141a, 1);
    xtr_ram_write32(m, 0x90ceda, 4);
    xtr_ram_write16(m, 0x903b1a, 1);
    xtr_ram_write16(m, 0x903b1c, 0);
    xtr_race_drivers_update(m, 4, &trace);
    expect(xtr_ram_read8(m, CONTROLS + 1) == 8 && xtr_ram_read8(m, CONTROLS) == 4 &&
           xtr_ram_read16(m, 0x903b1a) == UINT16_MAX && xtr_ram_read16(m, 0x903b1c) == UINT16_MAX &&
           xtr_ram_read16(m, AI + 0x20) == 0 && xtr_ram_read16(m, AI + 0x2c) == 0 &&
           xtr_ram_read16(m, 0x8e153a) == 1, "remote-first effect expires after applying to everyone but owner");
    return EXIT_SUCCESS;
}
