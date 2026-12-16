#ifndef XTR_NATIVE_STORAGE_H
#define XTR_NATIVE_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_LOW_END = 0x200000,
    XTR_RACE_END = 0xa00000,
    XTR_SOUND_MAILBOX = XTR_RACE_END,
    XTR_DATA_PAGE = 4096,
    XTR_STORAGE_END = XTR_SOUND_MAILBOX + XTR_DATA_PAGE,
};

/* The offsets are part of the bundled data layout, not a simulated bus.
 * Keep the three owners separate so renderer/asset spans cannot spill into
 * their neighbours. Each region remains at a stable host address. */
typedef struct {
    uint8_t *front, *race, *sound;
} XtrNativeStorage;

bool xtr_storage_create(XtrNativeStorage *storage);
void xtr_storage_destroy(XtrNativeStorage *storage);

static inline const uint8_t *xtr_storage_read_span(const XtrNativeStorage *storage,
                                                  uint32_t offset, uint64_t length)
{
    if (offset < XTR_LOW_END)
        return storage->front && length <= XTR_LOW_END - offset ? storage->front + offset : NULL;
    if (offset < XTR_RACE_END)
        return storage->race && length <= XTR_RACE_END - offset ? storage->race + (offset - XTR_LOW_END) : NULL;
    if (offset < XTR_STORAGE_END)
        return storage->sound && length <= XTR_STORAGE_END - offset ? storage->sound + (offset - XTR_SOUND_MAILBOX) : NULL;
    return NULL;
}

static inline uint8_t *xtr_storage_write_span(XtrNativeStorage *storage,
                                             uint32_t offset, uint64_t length)
{
    return (uint8_t *)xtr_storage_read_span(storage, offset, length);
}

/* The Amiga builds target the 68020 and later, which support unaligned
 * word and longword moves for the game's packed big-endian records. */
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
typedef struct __attribute__((packed, may_alias)) { uint16_t value; } XtrBeWord;
typedef struct __attribute__((packed, may_alias)) { uint32_t value; } XtrBeLong;
#endif

static inline uint16_t xtr_read_be16(const uint8_t *bytes)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    uint16_t value;
    __asm__("move.w %1,%0" : "=d"(value) : "m"(*(const XtrBeWord *)bytes) : "cc");
    return value;
#else
    return (uint16_t)((uint16_t)bytes[0] << 8 | bytes[1]);
#endif
}

static inline uint32_t xtr_read_be32(const uint8_t *bytes)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    uint32_t value;
    __asm__("move.l %1,%0" : "=d"(value) : "m"(*(const XtrBeLong *)bytes) : "cc");
    return value;
#else
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | bytes[3];
#endif
}

static inline void xtr_write_be16(uint8_t *bytes, uint16_t value)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    __asm__("move.w %1,%0" : "=m"(*(XtrBeWord *)bytes) : "d"(value) : "cc");
#else
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
#endif
}

static inline void xtr_write_be32(uint8_t *bytes, uint32_t value)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    __asm__("move.l %1,%0" : "=m"(*(XtrBeLong *)bytes) : "d"(value) : "cc");
#else
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
#endif
}

static inline uint8_t xtr_storage_peek8(const XtrNativeStorage *storage, uint32_t offset)
{
    const uint8_t *p = xtr_storage_read_span(storage, offset, 1);
    return p ? p[0] : 0xffu;
}

static inline uint16_t xtr_storage_peek16(const XtrNativeStorage *storage, uint32_t offset)
{
    const uint8_t *p = xtr_storage_read_span(storage, offset, 2);
    if (p) return xtr_read_be16(p);
    return (uint16_t)((uint16_t)xtr_storage_peek8(storage, offset) << 8 |
                      xtr_storage_peek8(storage, offset + 1));
}

static inline uint32_t xtr_storage_peek32(const XtrNativeStorage *storage, uint32_t offset)
{
    const uint8_t *p = xtr_storage_read_span(storage, offset, 4);
    if (p) return xtr_read_be32(p);
    return (uint32_t)xtr_storage_peek16(storage, offset) << 16 |
           xtr_storage_peek16(storage, offset + 2);
}

bool xtr_storage_load(XtrNativeStorage *storage, uint32_t offset, const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
#endif
