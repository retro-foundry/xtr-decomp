#ifndef XTR_RACE_CANVAS_H
#define XTR_RACE_CANVAS_H

#include <stdint.h>

enum { XTR_RACE_MAX_COLUMNS = 16384, XTR_RACE_MAX_ROWS = 4320, XTR_RACE_MAX_PIXELS = 7680 * 4320 };
enum { XTR_EXTENDED_DRAW_MULTIPLIER = 2 };
typedef enum { XTR_DRAW_ORIGINAL, XTR_DRAW_EXTENDED, XTR_DRAW_FULL } XtrDrawDistance;

/* One linear indexed surface per camera. Zero output_height denotes the
 * classic-height canvas used by original widescreen replays. */
typedef struct {
    const uint8_t *pixels;
    uint16_t columns, rows, count, output_width;
    uint16_t output_height, road_rows, base_road_rows;
    uint16_t pitch; /* Indexed bytes per row. Zero denotes a packed canvas. */
    uint16_t clear_sky_rows[4]; /* Implicit sky rows at the top of each camera. */
} XtrRaceCanvas;

static inline unsigned xtr_race_canvas_pitch(const XtrRaceCanvas *canvas)
{
    return canvas->pitch ? canvas->pitch : canvas->columns;
}

static inline unsigned xtr_race_panel_rows(unsigned rows, unsigned count, unsigned tall)
{
    const unsigned available = 256u / count;
    const unsigned native = rows * (tall ? 1u : 2u);
    return available < native ? available : native;
}

#endif
