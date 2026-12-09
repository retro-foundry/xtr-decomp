#include "frontend_art.h"
#include "race_art_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "frontend_art.c:%d: %s\n", __LINE__, #test); exit(1); } } while (0)

static uint32_t before[XTR_MENU_PIXELS], after[XTR_MENU_PIXELS];

static void ok(XtrArtFault fault)
{
    if (fault.status != XTR_FILE_OK || fault.reason) {
        fprintf(stderr, "art load failed for '%s' (%d): %s\n", fault.name, fault.status,
                fault.reason ? fault.reason : "file error");
        exit(1);
    }
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    XtrFrontendArt *art = NULL;
    const XtrArtFault missing = xtr_frontend_art_open(&art, "not-a-bundled-art-directory");
    CHECK(missing.status == XTR_FILE_ABSENT && !art && !strcmp(missing.name, "driver_portrait.idx"));
    ok(xtr_frontend_art_open(&art, argv[1]));
    CHECK(art && xtr_frontend_art_scene(art) == XTR_SCENE_TITLE);
    const XtrDriverGrid grid = {0};
    bool ready = false;

    xtr_frontend_art_background(art, XTR_SCENE_PREVIEW);
    xtr_frontend_art_compose(art, before, &grid);
    ok(xtr_frontend_art_preview(art, "Worlds/ace_Duplo.raw", false, &ready));
    CHECK(ready);
    xtr_frontend_art_compose(art, after, &grid);
    CHECK(memcmp(before, after, sizeof before));
    ok(xtr_frontend_art_preview(art, "Worlds/not-staged.raw", false, &ready));
    CHECK(!ready);
    xtr_frontend_art_compose(art, after, &grid);
    CHECK(!memcmp(before, after, sizeof before));

    xtr_frontend_art_background(art, XTR_SCENE_PICKER);
    ok(xtr_frontend_art_preview(art, "Layouts/Toxic_Refinery_3*.raw", true, &ready));
    CHECK(ready);
    xtr_frontend_art_compose(art, before, &grid);
    ok(xtr_frontend_art_preview(art, "Layouts/not-staged.raw", true, &ready));
    CHECK(!ready);
    xtr_frontend_art_compose(art, after, &grid);
    CHECK(!memcmp(before, after, sizeof before)); /* Missing replacement retains the map. */
    xtr_frontend_art_background(art, XTR_SCENE_PICKER);
    xtr_frontend_art_compose(art, after, &grid);
    CHECK(memcmp(before, after, sizeof before));

    xtr_frontend_art_background(art, XTR_SCENE_MENU);
    xtr_frontend_art_compose(art, before, &grid);
    ok(xtr_frontend_art_control_icon(art, 2));
    xtr_frontend_art_compose(art, after, &grid);
    CHECK(memcmp(before, after, sizeof before));
    xtr_frontend_art_clear_icon(art);
    xtr_frontend_art_compose(art, after, &grid);
    CHECK(!memcmp(before, after, sizeof before));

    CHECK(xtr_frontend_art_panel(art, XTR_PANEL_AWARD_PLACE, 0).reason);
    ok(xtr_frontend_art_panel(art, XTR_PANEL_CUP_AWARD, 0));
    ok(xtr_frontend_art_panel(art, XTR_PANEL_AWARD_PLACE, 1));
    CHECK(xtr_frontend_art_cup_place(art) == 2);
    ok(xtr_frontend_art_panel(art, XTR_PANEL_CUP_AWARD, 0));
    CHECK(!xtr_frontend_art_cup_place(art));
    ok(xtr_frontend_art_panel(art, XTR_PANEL_BONUS, 0));
    ok(xtr_frontend_art_panel(art, XTR_PANEL_GAME_OVER, 0));
    ok(xtr_frontend_art_panel(art, XTR_PANEL_LAP_RECORD, 0));
    ok(xtr_frontend_art_panel(art, XTR_PANEL_SPONSOR, 0));
    xtr_frontend_art_close(art);

    XtrRaceArt race;
    ok(xtr_race_art_load(argv[1], &race));
    uint8_t rgb[XTR_LIGHT_COLOURS * 3];
    CHECK(xtr_asset_read_exact(argv[1], "race-countdown.rgb", false, rgb, sizeof rgb) == XTR_FILE_OK);
    for (unsigned i = 0; i < XTR_LIGHT_COLOURS; ++i)
        CHECK(race.light_palette[i] == ((uint32_t)rgb[i * 3] << 16 | (uint32_t)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2]));
    return 0;
}
