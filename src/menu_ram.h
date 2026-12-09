#ifndef XTR_MENU_RAM_H
#define XTR_MENU_RAM_H

#include "menu_frontend.h"

static inline uint8_t xtr_menu_read8(XtrMenuMemory m, uint32_t address)
{
    return *m.span(m.context, address, 1);
}

static inline uint16_t xtr_menu_read16(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = m.span(m.context, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static inline uint32_t xtr_menu_read32(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = m.span(m.context, address, 4);
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static inline void xtr_menu_write8(XtrMenuMemory m, uint32_t address, uint8_t value)
{
    *m.span(m.context, address, 1) = value;
}

static inline void xtr_menu_write16(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = m.span(m.context, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static inline void xtr_menu_write32(XtrMenuMemory m, uint32_t address, uint32_t value)
{
    uint8_t *p = m.span(m.context, address, 4);
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

#endif
