#include "race_effects.h"

#include <stdlib.h>
#include <string.h>

enum { VECTORS = 0x100, FIRST = 0x400, SECOND = 0x410, ART = 0x480 };

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(uint8_t *p, uint32_t value)
{
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static uint8_t *memory(void *context, uint32_t address, uint32_t bytes)
{
    if (address > 0x800 || bytes > 0x800 - address)
        abort();
    return (uint8_t *)context + address;
}

static bool check_dust(void)
{
    uint8_t dust[XTR_DUST_CARS * XTR_DUST_BANK_BYTES] = {0};
    for (unsigned car = 0; car < XTR_DUST_CARS; ++car)
        set_word(dust + car * XTR_DUST_BANK_BYTES, 0xffff);
    set_word(dust, 2);
    uint8_t *const short_lived = dust + 2 + 16, *const cyclic = short_lived + 16, *const airborne = cyclic + 16;
    set_word(short_lived, 0xffff);
    set_word(short_lived + 2, 600);
    set_long(short_lived + 12, 100);
    set_word(cyclic, 0xfff6);
    set_word(cyclic + 2, 650);
    set_long(cyclic + 12, 87);
    set_word(airborne + 2, 700);
    set_word(airborne + 6, 60);
    set_word(airborne + 8, (uint16_t)-100);
    set_long(airborne + 12, 93);
    if (!xtr_tick_race_dust(dust, 105, 6) || word(short_lived + 10) != 2 ||
        word(cyclic + 10) != 3 || word(airborne + 6) || word(airborne + 8) != (uint16_t)-137 ||
        word(airborne + 10) != 2 || word(airborne + 18) != 0xffff || word(dust) != 2)
        return false;
    if (!xtr_tick_race_dust(dust, 108, 6) || word(cyclic + 2) ||
        word(short_lived + 10) != 4 || word(dust) != 1)
        return false;
    if (!xtr_tick_race_dust(dust, 110, 6) || word(short_lived + 2) ||
        !word(airborne + 2) || word(dust))
        return false;
    if (!xtr_tick_race_dust(dust, 113, 6) || word(airborne + 2) || word(dust) != 0xffff)
        return false;

    uint8_t *const next_car = dust + XTR_DUST_BANK_BYTES, *const falling = next_car + 2;
    set_word(next_car, 0);
    set_word(falling + 2, 800);
    set_word(falling + 6, 250);
    set_word(falling + 8, (uint16_t)-111);
    set_long(falling + 12, 113);
    if (!xtr_tick_race_dust(dust, 114, 0) || word(falling + 6) != 139 ||
        word(falling + 8) != (uint16_t)-148 || word(next_car))
        return false;
    return xtr_tick_race_dust(dust, 115, 0) && word(next_car) == 0xffff &&
           !word(falling + 2) && word(falling + 8) == (uint16_t)-185;
}

int main(void)
{
    if (!check_dust()) return EXIT_FAILURE;
    uint8_t ram[0x800] = {0};
    uint8_t slots[XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES] = {0};
    uint8_t *const a = slots + XTR_TRANSIENT_BYTES, *const b = slots + 3 * XTR_TRANSIENT_BYTES;
    uint8_t *const first = ram + FIRST, *const second = ram + SECOND;
    const XtrEffectMemory effect = {ram, memory, VECTORS, ART};
    XtrTransientState state = {.active_last = 1, .object_last = 2};

    /* Empty slots do not consume the entry count, and a retiring
     * controller cannot cause the subsequent live slot to be skipped. */
    set_long(a + 2, FIRST);
    set_word(a + 6, 1);
    set_word(first + 2, 90);
    set_word(first + 6, 1);
    set_word(b, 3);
    set_long(b + 2, SECOND);
    set_word(b + 6, 1);
    set_word(second + 2, 120);
    if (!xtr_tick_transient_effects(effect, &state, slots) || state.active_last != 0xffff ||
        state.object_last != 2 || state.visited != 4 || state.last_kind != 3 || state.last_object != SECOND ||
        longword(a + 2) || longword(b + 2) || word(first + 2) != 90 || word(first + 6) ||
        longword(first + 8) != ART + 88 || word(second + 14) != (uint16_t)-5)
        return EXIT_FAILURE;

    set_word(ram + VECTORS + 2, 0x7fff);
    set_word(ram + VECTORS + 2 + 0x168, 0x8000);
    set_word(ram + ART, 3);
    set_word(ram + ART + 4, 7);
    memset(a, 0, XTR_TRANSIENT_BYTES);
    set_word(a, 2);
    set_long(a + 2, FIRST);
    set_word(a + 14, (uint16_t)-2);
    set_word(a + 16, 1);
    set_word(first + 4, 120);
    set_word(first + 6, 6);
    set_long(first + 8, ART);
    state.active_last = 0;
    if (!xtr_tick_transient_effects(effect, &state, slots) || word(a + 6) != 1 ||
        word(a + 8) != 7 || longword(a + 14) || word(first + 14) != (uint16_t)-2 ||
        word(first + 2) != 89 || word(first + 4) != 120 || word(first + 6) != 3)
        return EXIT_FAILURE;
    set_word(a + 14, 3);
    set_word(a + 16, 1);
    if (!xtr_tick_transient_effects(effect, &state, slots) || word(a + 8) != 6 ||
        longword(a + 14) != 1 || word(first + 2) != 89 || word(first + 4) != 121 || word(first + 6))
        return EXIT_FAILURE;
    set_word(a + 6, 2);
    set_word(a + 8, 0);
    if (!xtr_tick_transient_effects(effect, &state, slots) || state.active_last != 0xffff ||
        state.object_last != 2 || longword(a + 2) || word(first + 2) != 89)
        return EXIT_FAILURE;

    state.active_last = 0;
    set_word(a, 1);
    set_long(a + 2, FIRST);
    set_word(a + 10, 20);
    set_word(first + 6, 199);
    if (!xtr_tick_transient_effects(effect, &state, slots) || word(a + 10) != 32 ||
        state.active_last != 0xffff || state.object_last != 1 || word(first + 6) || word(first + 2))
        return EXIT_FAILURE;

    state.active_last = 0;
    set_word(a, 4);
    set_long(a + 2, FIRST);
    set_word(a + 6, 0);
    set_word(a + 8, 0);
    set_word(a + 10, 1);
    set_word(first + 2, 90);
    if (!xtr_tick_transient_effects(effect, &state, slots) || word(a + 6) != 10 ||
        word(a + 10) || word(a + 8) != 3 || word(first + 14) != 0xffff)
        return EXIT_FAILURE;
    set_word(a + 6, 0);
    set_word(a + 8, 0);
    if (!xtr_tick_transient_effects(effect, &state, slots) || state.active_last != 0xffff ||
        state.object_last || word(first + 2))
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
