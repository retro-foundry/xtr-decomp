#include "race_effect_tick.h"
#include "race_ram.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expression) do { \
    if (!(expression)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expression); return EXIT_FAILURE; } \
} while (0)

enum {
    BASE = 0x8e0000, STACK = 0x8e4001, RESUME = 0x91d210, COUNT = 0x903558, SHOTS = 0x90355a,
    MOTION_TABLE = 0x918928, DUST = 0x902372, LIFE = 28, DELAY = 34,
};
static uint8_t ram[0x50000];

static uint8_t *fixture_span(void *context, uint32_t address, uint32_t size)
{
    (void)context;
    const uint32_t offset = address - BASE;
    if (offset >= sizeof ram || size > sizeof ram - offset) abort();
    return ram + offset;
}

int main(void)
{
    const XtrEffectMemory m = {.memory = fixture_span};
    XtrCallbackState frame = {.pc = XTR_EFFECT_PROJECTILE_FIELD};
    frame.a[7] = STACK;
    frame.d[6] = 0xf00dffffu;
    xtr_ram_write32(m, STACK, RESUME);
    xtr_ram_write16(m, 0x8e1540, 0x8000); /* Arena has no roadside shape aliases. */

    const uint32_t first = SHOTS + 2 * XTR_PROJECTILE_BYTES, second = SHOTS + 7 * XTR_PROJECTILE_BYTES;
    const uint32_t past = SHOTS + 8 * XTR_PROJECTILE_BYTES;
    xtr_ram_write16(m, COUNT, 1);
    xtr_ram_write32(m, MOTION_TABLE + 4, 0x91891a); /* Timed object with no motion in the authored table. */
    xtr_ram_write16(m, first, 1);
    xtr_ram_write16(m, first + LIFE, 40);
    xtr_ram_write16(m, first + DELAY, 0);
    xtr_ram_write16(m, second, 1);
    xtr_ram_write16(m, second + LIFE, 54);
    xtr_ram_write16(m, second + DELAY, 0xfffe);
    xtr_ram_write16(m, past, 1);
    xtr_ram_write16(m, past + LIFE, 73);
    for (unsigned i = 1; i < XTR_DUST_CARS; ++i) xtr_ram_write16(m, DUST + i * XTR_DUST_BANK_BYTES, UINT16_MAX);
    xtr_ram_write16(m, DUST + 4, UINT16_MAX); /* Non-drawn slot consumes the one live entry. */

    XtrEffectFault result = xtr_effect_tick_projectiles(&frame, m);
    CHECK(!result.reason && frame.pc == RESUME && frame.a[7] == STACK + 4 && frame.a[2] == second);
    CHECK(frame.d[6] == 0xf00dffffu && xtr_ram_read16(m, COUNT) == 1);
    CHECK(xtr_ram_read16(m, first + LIFE) == 39 && xtr_ram_read16(m, first + DELAY) == UINT16_MAX);
    CHECK(xtr_ram_read16(m, second + LIFE) == 53 && xtr_ram_read16(m, second + DELAY) == 0xfffe);
    CHECK(xtr_ram_read16(m, past + LIFE) == 73); /* Visits only the count captured at entry. */
    CHECK(xtr_ram_read16(m, DUST + 4 + XTR_EFFECT_OBJECT_BYTES) == UINT16_MAX);

    frame.pc = XTR_EFFECT_PROJECTILE_FIELD;
    frame.a[7] = STACK;
    xtr_ram_write16(m, COUNT, XTR_PROJECTILE_SLOTS);
    result = xtr_effect_tick_projectiles(&frame, m);
    CHECK(result.reason && result.address == SHOTS && frame.a[7] == STACK);
    CHECK(xtr_ram_read16(m, first + LIFE) == 39);

    xtr_ram_write16(m, COUNT, 0);
    xtr_ram_write16(m, first, 2); /* Outside the witness route, without a motion entry. */
    result = xtr_effect_tick_projectiles(&frame, m);
    CHECK(result.reason && result.address == first && frame.a[7] == STACK);
    return EXIT_SUCCESS;
}
