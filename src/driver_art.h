#ifndef XTR_DRIVER_ART_H
#define XTR_DRIVER_ART_H

#include "menu_art.h"
#include "menu_driver.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_DRIVER_PORTRAIT_BYTES = 9 * 48 * 52, XTR_DRIVER_VEHICLE_BYTES = 9 * 80 * 64,
    XTR_DRIVER_NAME_BYTES = 9 * 80 * 16, XTR_DRIVER_MARKER_BYTES = XTR_DRIVER_PADS * 32 * 26,
    XTR_DRIVER_PANEL_BYTES = 160 * 111,
};

typedef struct {
    unsigned driver;
    bool confirmed;
} XtrDriverTile;

typedef struct {
    XtrDriverTile players[XTR_DRIVER_PADS];
    unsigned count;
} XtrDriverGrid;

typedef struct {
    const uint8_t *portrait, *vehicle, *name, *markers, *inactive, *confirmed;
} XtrDriverArt;

void xtr_draw_driver_grid(uint8_t indices[XTR_MENU_PIXELS], const XtrDriverArt *art, const XtrDriverGrid *grid);
void xtr_draw_season_driver(uint8_t indices[XTR_MENU_PIXELS], const XtrDriverArt *art, unsigned driver);

#ifdef __cplusplus
}
#endif
#endif
