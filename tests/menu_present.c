#include "menu_present.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "menu_present.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)
#define AT(x,y) frame[(y) * XTR_MENU_WIDTH + (x)]

static uint32_t frame[XTR_MENU_PIXELS], colors[7][XTR_MENU_PALETTE_COLORS];
static uint8_t background[XTR_MENU_PIXELS], preview_box[224 * 35], world[160 * 100], layout[160 * 160];
static uint8_t sponsor[80 * 65], game_over[192 * 95], lap_record[192 * 133], trophies[3 * 128 * 68], controls[4 * 32 * 24];
static uint8_t font[XTR_MENU_FONT_BYTES], buttons[XTR_MENU_BUTTON_ART_BYTES], small[XTR_MENU_SMALL_BUTTON_ART_BYTES];
static uint8_t portrait[XTR_DRIVER_PORTRAIT_BYTES], vehicle[XTR_DRIVER_VEHICLE_BYTES], name[XTR_DRIVER_NAME_BYTES];
static uint8_t markers[XTR_DRIVER_MARKER_BYTES], inactive[XTR_DRIVER_PANEL_BYTES], confirmed[XTR_DRIVER_PANEL_BYTES];

int main(void)
{
    uint8_t rgb[XTR_MENU_PALETTE_COLORS * 3] = {0};
    for (unsigned p = 0; p < 7; ++p) {
        for (unsigned i = 0; i < XTR_MENU_PALETTE_COLORS; ++i) {
            rgb[i * 3] = (uint8_t)(p + 1);
            rgb[i * 3 + 1] = 123;
            rgb[i * 3 + 2] = (uint8_t)i;
        }
        xtr_menu_unpack_palette(colors[p], rgb);
    }
    CHECK(colors[6][255] == 0xff077bffu);
    background[0] = 1;
    const XtrMenuBackdrop backdrops[6] = {
        {background, colors[0]}, {background, colors[1]}, {background, colors[2]},
        {background, colors[3]}, {background, colors[4]}, {background, colors[5]},
    };
    XtrMenuSceneArt art = {
        .title = backdrops[0], .menu = backdrops[1], .driver = backdrops[2],
        .preview = backdrops[3], .award = backdrops[4], .bonus = backdrops[5],
        .drivers = {portrait, vehicle, name, markers, inactive, confirmed},
        .preview_box = preview_box, .preview_world = world,
        .sponsor = sponsor, .game_over = game_over, .lap_record = lap_record,
        .cup_positions = trophies, .controls = controls, .game_over_palette = colors[6],
        .font = font, .buttons = buttons, .small_buttons = small,
    };
    XtrMenuOverlay overlay = {0};
    XtrDriverGrid grid = {0};
    XtrMenuSceneView view = {.scene = XTR_SCENE_TITLE, .overlay = &overlay, .grid = &grid};
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[0][1]);

    buttons[0] = 7;
    buttons[9 * 45 * 64] = 1;
    view.scene = XTR_SCENE_MENU;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[1][1] && AT(32, 4) == colors[1][7]);
    inactive[0] = 5;
    view.scene = XTR_SCENE_DRIVER;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[2][5] && AT(160, 111) == colors[2][5]);

    preview_box[0] = 2;
    world[0] = 3;
    view.scene = XTR_SCENE_PREVIEW;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[3][1] && AT(48, 6) == colors[3][2] && AT(80, 64) == colors[3][3]);
    art.preview_layout = layout;
    layout[4 * 160] = 4;
    view.scene = XTR_SCENE_PICKER;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[1][1] && AT(48, 6) == colors[1][2] && AT(80, 64) == colors[3][4]);
    font[('A' - ' ') * 64] = 3;
    CHECK(xtr_menu_put_glyph(&overlay, 'A', 6, 8, 0));
    xtr_menu_present(frame, &art, view);
    CHECK(AT(80, 64) == colors[1][243] && AT(81, 64) == colors[3][0]);
    xtr_menu_clear_text(&overlay);

    view.scene = XTR_SCENE_RESULTS;
    sponsor[0] = 6;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(224, 189) == colors[1][6] && AT(48, 6) == colors[1][2]);
    view.scene = XTR_SCENE_GAME_OVER;
    game_over[0] = 6;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[6][1] && AT(64, 80) == colors[6][6]);
    view.scene = XTR_SCENE_LAP_RECORD;
    lap_record[0] = 6;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(64, 61) == colors[1][6]);
    view.scene = XTR_SCENE_CUP_AWARD;
    view.award_place = 3;
    trophies[2 * 128 * 68] = 8;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[4][1] && AT(96, 72) == colors[4][8]);
    view.scene = XTR_SCENE_SEASON_GARAGE;
    portrait[0] = 9;
    portrait[XTR_DRIVER_COUNT * 48 * 52] = 0xff;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(8, 56) == colors[1][9] && AT(48, 6) == colors[1][2]);
    view.scene = XTR_SCENE_BONUS;
    view.control_icon = 4;
    controls[3 * 32 * 24] = 10;
    xtr_menu_present(frame, &art, view);
    CHECK(AT(0, 0) == colors[5][1] && AT(256, 72) == colors[5][10]);
    puts("All menu backgrounds, track layout palette, panels and text order passed");
    return EXIT_SUCCESS;
}
