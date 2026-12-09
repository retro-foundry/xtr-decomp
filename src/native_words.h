#ifndef XTR_NATIVE_WORDS_H
#define XTR_NATIVE_WORDS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    XTR_FLAG_CARRY = 1, XTR_FLAG_OVERFLOW = 2, XTR_FLAG_ZERO = 4,
    XTR_FLAG_NEGATIVE = 8, XTR_FLAG_EXTEND = 16,
};

typedef struct {
    uint32_t value;
    uint8_t flags;
} XtrWordResult;

/* These are the result widths used between lifted callbacks. The game
 * carries just the flags that a subsequent callback may read. */
static inline uint32_t xtr_word_mask(unsigned bits)
{
    return UINT32_MAX >> (32u - bits);
}

static inline XtrWordResult xtr_word_test(uint32_t value, unsigned bits)
{
    value &= xtr_word_mask(bits);
    XtrWordResult r = {value, (uint8_t)(value == 0 ? XTR_FLAG_ZERO :
                                       (value >> (bits - 1)) ? XTR_FLAG_NEGATIVE : 0)};
    return r;
}

static inline XtrWordResult xtr_word_sum(uint32_t left, uint32_t right, unsigned bits, bool subtract)
{
    const uint32_t mask = xtr_word_mask(bits), sign = UINT32_C(1) << (bits - 1);
    left &= mask;
    right &= mask;
    const uint64_t sum = (uint64_t)left + right;
    XtrWordResult r = xtr_word_test(subtract ? left - right : (uint32_t)sum, bits);
    const bool changed_sign = ((left ^ r.value) & sign) != 0;
    const bool opposite_operands = ((left ^ right) & sign) != 0;
    const bool overflow = changed_sign && opposite_operands == subtract;
    if (overflow) r.flags |= XTR_FLAG_OVERFLOW;
    if (subtract ? left < right : sum > mask) r.flags |= XTR_FLAG_CARRY;
    return r;
}

static inline XtrWordResult xtr_word_shift_right(uint32_t value, unsigned count, unsigned bits)
{
    value &= xtr_word_mask(bits);
    XtrWordResult r = xtr_word_test(count >= bits ? 0 : value >> count, bits);
    if (count && count <= bits && ((value >> (count - 1)) & 1u))
        r.flags |= XTR_FLAG_CARRY;
    return r;
}

#endif
