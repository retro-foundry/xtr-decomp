#ifndef XTR_PCM_MIX_H
#define XTR_PCM_MIX_H

#include <stddef.h>
#include <stdint.h>

/* Mix one side of a stereo buffer until the requested count is reached or
   the source runs out. Leave the full 32.32 phase for the caller's reload. */
static inline size_t xtr_pcm_mix_span(const uint8_t *source, uint32_t length, int16_t *output,
                                      size_t count, int gain, uint64_t step, uint64_t *phase)
{
#if defined(__amigaos__) && defined(__GNUC__) && defined(__m68k__)
    if (count && !(step >> 32)) {
        const uint32_t increment = (uint32_t)step;
        uint32_t index = (uint32_t)(*phase >> 32), fraction = (uint32_t)*phase;
        uint32_t value;
        size_t remaining = count;
        /* Resampling below the output rate repeats the scaled value until
           adding the fractional step carries into the source position. */
        __asm__ volatile (
            "1:\n\t"
            "move.b (%[source],%[index].l),%[value]\n\t"
            "ext.w %[value]\n\t"
            "muls.w %[gain],%[value]\n"
            "2:\n\t"
            "add.w %[value],(%[output])\n\t"
            "addq.l #4,%[output]\n\t"
            "add.l %[increment],%[fraction]\n\t"
            "bcs.s 3f\n\t"
            "subq.l #1,%[remaining]\n\t"
            "bne.s 2b\n\t"
            "bra.s 4f\n"
            "3:\n\t"
            "addq.l #1,%[index]\n\t"
            "subq.l #1,%[remaining]\n\t"
            "beq.s 4f\n\t"
            "cmp.l %[length],%[index]\n\t"
            "bcs.s 1b\n"
            "4:"
            : [output] "+&a" (output), [index] "+&d" (index), [fraction] "+&d" (fraction),
              [remaining] "+&d" (remaining), [value] "=&d" (value)
            : [source] "a" (source), [length] "d" (length), [increment] "d" (increment), [gain] "d" (gain)
            : "cc", "memory");
        *phase = (uint64_t)index << 32 | fraction;
        return count - remaining;
    }
#endif
    uint64_t position = *phase;
    size_t written = 0;
    while (written < count) {
        const int sample = (int8_t)source[(uint32_t)(position >> 32)];
        output[2 * written] = (int16_t)(output[2 * written] + sample * gain);
        ++written;
        position += step;
        if ((uint32_t)(position >> 32) >= length) break;
    }
    *phase = position;
    return written;
}

#endif
