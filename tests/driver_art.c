#include "driver_art.h"

#include <stdlib.h>
#include <string.h>

static uint8_t screen[XTR_MENU_PIXELS];
static uint8_t portrait[XTR_DRIVER_PORTRAIT_BYTES], vehicle[XTR_DRIVER_VEHICLE_BYTES];
static uint8_t name[XTR_DRIVER_NAME_BYTES], markers[XTR_DRIVER_MARKER_BYTES];
static uint8_t inactive[XTR_DRIVER_PANEL_BYTES], confirmed[XTR_DRIVER_PANEL_BYTES];

static unsigned at(unsigned x, unsigned y)
{
    return y * XTR_MENU_WIDTH + x;
}

int main(void)
{
    const XtrDriverArt art = {portrait, vehicle, name, markers, inactive, confirmed};
    const XtrDriverGrid grid = {.count = 3, .players = {{7, true}, {1, false}, {0, false}}};
    for (unsigned i = 0; i < XTR_DRIVER_COUNT; ++i) {
        portrait[i * 48 * 52] = (uint8_t)(0x70 + i);
        name[i * 80 * 16] = (uint8_t)(0x20 + i);
        vehicle[i * 80 * 64] = (uint8_t)(0x10 + i);
    }
    portrait[XTR_DRIVER_COUNT * 48 * 52] = 0x0f;
    name[XTR_DRIVER_COUNT * 80 * 16] = vehicle[XTR_DRIVER_COUNT * 80 * 64] = 0xff;
    confirmed[8 * 160 + 8] = 0x08;
    markers[0] = 1;
    markers[32 * 26] = 2;
    markers[2 * 32 * 26] = 3;
    memset(inactive, 0x31, sizeof inactive);
    memset(screen, 0x80, sizeof screen);
    xtr_draw_driver_grid(screen, &art, &grid);
    if (screen[at(8, 8)] != 0x8f || screen[at(9, 8)] != 0x80 ||
        screen[at(74, 6)] != 0x27 || screen[at(68, 35)] != 0x17 ||
        screen[at(168, 8)] != 0x81 || screen[at(8, 119)] != 0x80 ||
        screen[at(160, 111)] != 0x31 || screen[at(319, 221)] != 0x31 ||
        screen[at(279, 223)] != 241 || screen[at(111, 223)] != 242 ||
        screen[at(83, 223)] != 243 || screen[at(84, 223)] != 0x80)
        return EXIT_FAILURE;

    memset(screen, 0x80, sizeof screen);
    xtr_draw_season_driver(screen, &art, 7);
    return screen[at(8, 56)] == 0x87 && screen[at(74, 54)] == 0x27 &&
           screen[at(68, 83)] == 0x17 && screen[at(8, 8)] == 0x80 &&
           screen[at(279, 223)] == 0x80 ? EXIT_SUCCESS : EXIT_FAILURE;
}
