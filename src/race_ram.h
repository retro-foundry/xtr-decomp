#ifndef XTR_RACE_RAM_H
#define XTR_RACE_RAM_H

#include "race_effects.h"

/* Authored records are byte-packed, including a few odd-address words.
 * The host supplies the checked span. No native type punning is needed. */
static inline uint8_t xtr_ram_read8(XtrEffectMemory m, uint32_t at)
{
    return *m.memory(m.context, at, 1);
}

static inline uint16_t xtr_ram_read16(XtrEffectMemory m, uint32_t at)
{
    const uint8_t *p = m.memory(m.context, at, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static inline uint32_t xtr_ram_read32(XtrEffectMemory m, uint32_t at)
{
    const uint8_t *p = m.memory(m.context, at, 4);
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static inline void xtr_ram_write8(XtrEffectMemory m, uint32_t at, uint8_t v)
{
    *m.memory(m.context, at, 1) = v;
}

static inline void xtr_ram_write16(XtrEffectMemory m, uint32_t at, uint16_t v)
{
    uint8_t *p = m.memory(m.context, at, 2);
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void xtr_ram_write32(XtrEffectMemory m, uint32_t at, uint32_t v)
{
    uint8_t *p = m.memory(m.context, at, 4);
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static inline uint32_t xtr_ram_word_index(uint16_t n)
{
    return n & 0x8000u ? UINT32_C(0xffff0000) | n : n;
}

#endif
