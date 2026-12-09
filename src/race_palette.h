#ifndef XTR_RACE_PALETTE_H
#define XTR_RACE_PALETTE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_COURSE_PALETTE_FIRST = 224, XTR_COURSE_PALETTE_SIZE = 32 };

typedef enum {
    XTR_PALETTE_HELD, XTR_PALETTE_ROTATED, XTR_PALETTE_INVALID,
} XtrPaletteStep;

typedef struct {
    uint16_t high, low;
} XtrPaletteWords;

XtrPaletteWords xtr_split_course_rgb(uint32_t rgb);
XtrPaletteStep xtr_course_palette_tick(uint8_t *range, size_t size,
    const uint8_t authored[XTR_COURSE_PALETTE_SIZE * 4], uint32_t live[XTR_COURSE_PALETTE_SIZE]);

#ifdef __cplusplus
}
#endif
#endif
