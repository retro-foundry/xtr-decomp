#ifndef XTR_RACE_CANVAS_H
#define XTR_RACE_CANVAS_H

#include <stdint.h>

enum { XTR_RACE_MAX_COLUMNS = 16384 };

/* One linear indexed surface per camera, all at the native source height. */
typedef struct {
    const uint8_t *pixels;
    uint16_t columns, rows, count, output_width;
} XtrRaceCanvas;

#endif
