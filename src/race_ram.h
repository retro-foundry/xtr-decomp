#ifndef XTR_RACE_RAM_H
#define XTR_RACE_RAM_H

#include "race_effects.h"
#include "native_storage.h"

/* The live game owns a stable race bank. Leave other regions and callers
 * with custom memory maps to the original checked span callback. */
static inline uint8_t *xtr_ram_span(XtrEffectMemory m, uint32_t at, uint32_t size)
{
    const uint32_t offset = at - XTR_LOW_END;
    if (offset < XTR_RACE_END - XTR_LOW_END && size <= XTR_RACE_END - XTR_LOW_END - offset && m.race_ram)
        return m.race_ram + offset;
    return m.memory(m.context, at, size);
}

static inline uint8_t xtr_ram_read8(XtrEffectMemory m, uint32_t at)
{
    return *xtr_ram_span(m, at, 1);
}

static inline uint16_t xtr_ram_read16(XtrEffectMemory m, uint32_t at)
{
    return xtr_read_be16(xtr_ram_span(m, at, 2));
}

static inline uint32_t xtr_ram_read32(XtrEffectMemory m, uint32_t at)
{
    return xtr_read_be32(xtr_ram_span(m, at, 4));
}

static inline void xtr_ram_write8(XtrEffectMemory m, uint32_t at, uint8_t v)
{
    *xtr_ram_span(m, at, 1) = v;
}

static inline void xtr_ram_write16(XtrEffectMemory m, uint32_t at, uint16_t v)
{
    xtr_write_be16(xtr_ram_span(m, at, 2), v);
}

static inline void xtr_ram_write32(XtrEffectMemory m, uint32_t at, uint32_t v)
{
    xtr_write_be32(xtr_ram_span(m, at, 4), v);
}

static inline uint32_t xtr_ram_word_index(uint16_t n)
{
    return n & 0x8000u ? UINT32_C(0xffff0000) | n : n;
}

#endif
