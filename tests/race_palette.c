#include "race_palette.h"

#include <stdlib.h>
#include <string.h>

int main(void)
{
    const XtrPaletteWords packed = xtr_split_course_rgb(0x00a1b2c3);
    if (packed.high != 0xabc || packed.low != 0x123)
        return EXIT_FAILURE;
    const uint8_t authored[XTR_COURSE_PALETTE_SIZE * 4] = {
        0, 0xa1, 0xb2, 0xc3, 0, 0x2f, 0xed, 5, 0xff, 0xd4, 0x80, 0xea,
    };
    uint32_t live[XTR_COURSE_PALETTE_SIZE] = {0xa1b2c3, 0x2fed05, 0xd480ea, 0x123456};
    uint8_t contiguous[] = {0, 0, 0, 1, 0, 1, 0, 0, 0, 3, 0, 224, 0, 226};
    if (xtr_course_palette_tick(contiguous, sizeof contiguous, authored, live) != XTR_PALETTE_HELD ||
        contiguous[5] != 0 || contiguous[7] != 0 || live[0] != 0xa1b2c3 ||
        xtr_course_palette_tick(contiguous, sizeof contiguous, authored, live) != XTR_PALETTE_ROTATED ||
        contiguous[5] != 1 || contiguous[7] != 1 ||
        live[0] != 0xd480ea || live[1] != 0xa1b2c3 || live[2] != 0x2fed05 || live[3] != 0x123456)
        return EXIT_FAILURE;
    contiguous[5] = 0;
    contiguous[7] = 2;
    if (xtr_course_palette_tick(contiguous, sizeof contiguous, authored, live) != XTR_PALETTE_ROTATED ||
        contiguous[7] != 0 || live[0] != 0xa1b2c3 || live[1] != 0x2fed05 || live[2] != 0xd480ea)
        return EXIT_FAILURE;

    uint8_t sequence[] = {0, 1, 0, 8, 0, 0, 0, 0, 0, 4, 0, 224, 0, 225, 0, 226, 0, 225};
    if (xtr_course_palette_tick(sequence, sizeof sequence, authored, live) != XTR_PALETTE_ROTATED ||
        sequence[5] != 8 || sequence[7] != 1 ||
        live[0] != 0x2fed05 || live[1] != 0xd480ea || live[2] != 0x2fed05 || live[3] != 0x123456)
        return EXIT_FAILURE;
    sequence[5] = 0;
    sequence[17] = 123;
    uint32_t saved[XTR_COURSE_PALETTE_SIZE];
    memcpy(saved, live, sizeof live);
    if (xtr_course_palette_tick(sequence, sizeof sequence, authored, live) != XTR_PALETTE_INVALID ||
        xtr_course_palette_tick(sequence, 11, authored, live) != XTR_PALETTE_INVALID ||
        sequence[5] || sequence[7] != 1 || memcmp(live, saved, sizeof live))
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
