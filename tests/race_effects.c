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

int main(void)
{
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
