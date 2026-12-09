#include "menu_present.h"

#include <string.h>

void xtr_menu_unpack_palette(uint32_t palette[XTR_MENU_PALETTE_COLORS],
                             const uint8_t rgb[XTR_MENU_PALETTE_COLORS * 3])
{
    for (unsigned i = 0; i < XTR_MENU_PALETTE_COLORS; ++i)
        palette[i] = 0xff000000u | (uint32_t)rgb[i * 3] << 16 | (uint32_t)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
}

static XtrMenuBackdrop choose_backdrop(const XtrMenuSceneArt *art, XtrMenuScene scene)
{
    switch (scene) {
    case XTR_SCENE_TITLE: return art->title;
    case XTR_SCENE_DRIVER: return art->driver;
    case XTR_SCENE_PREVIEW: return art->preview;
    case XTR_SCENE_CUP_AWARD: return art->award;
    case XTR_SCENE_BONUS: return art->bonus;
    default: return art->menu;
    }
}

static void stamp(uint8_t indices[XTR_MENU_PIXELS], unsigned x, unsigned y,
                  const uint8_t *source, unsigned width, unsigned height)
{
    for (unsigned row = 0; row < height; ++row)
        memcpy(indices + (y + row) * XTR_MENU_WIDTH + x, source + row * width, width);
}

void xtr_menu_present(uint32_t frame[XTR_MENU_PIXELS], const XtrMenuSceneArt *art, XtrMenuSceneView view)
{
    const XtrMenuBackdrop backdrop = choose_backdrop(art, view.scene);
    const uint32_t *palette = view.scene == XTR_SCENE_GAME_OVER ? art->game_over_palette : backdrop.palette;
    uint8_t indices[XTR_MENU_PIXELS];
    memcpy(indices, backdrop.pixels, sizeof(indices));

    switch (view.scene) {
    case XTR_SCENE_DRIVER:
        xtr_draw_driver_grid(indices, &art->drivers, view.grid);
        break;
    case XTR_SCENE_PICKER:
    case XTR_SCENE_PREVIEW:
    case XTR_SCENE_RESULTS:
    case XTR_SCENE_SEASON_GARAGE:
        stamp(indices, 48, 6, art->preview_box, 224, 35);
        if (view.scene == XTR_SCENE_PREVIEW && art->preview_world)
            stamp(indices, 80, 64, art->preview_world, 160, 100);
        if (view.scene == XTR_SCENE_SEASON_GARAGE)
            xtr_draw_season_driver(indices, &art->drivers, view.season_driver);
        if (view.scene == XTR_SCENE_RESULTS)
            stamp(indices, 224, 189, art->sponsor, 80, 65);
        break;
    case XTR_SCENE_GAME_OVER:
        stamp(indices, 64, 80, art->game_over, 192, 95);
        break;
    case XTR_SCENE_LAP_RECORD:
        stamp(indices, 64, 61, art->lap_record, 192, 133);
        break;
    case XTR_SCENE_CUP_AWARD:
        if (view.award_place && view.award_place <= 3)
            stamp(indices, 96, 72, art->cup_positions + (view.award_place - 1) * 128u * 68u, 128, 68);
        break;
    default:
        break;
    }
    if (view.control_icon && view.control_icon <= 4)
        stamp(indices, 256, 72, art->controls + (view.control_icon - 1) * 32u * 24u, 32, 24);
    for (unsigned i = 0; i < XTR_MENU_PIXELS; ++i) frame[i] = palette[indices[i]];

    /* The layout shares the track preview palette, even when shown over
     * the picker background. Like in the original, text is drawn last. */
    if (art->preview_layout && (view.scene == XTR_SCENE_PREVIEW || view.scene == XTR_SCENE_PICKER))
        for (unsigned y = 0; y < 160; ++y)
            for (unsigned x = 0; x < 160; ++x)
                frame[(y + 60) * XTR_MENU_WIDTH + x + 80] = art->preview.palette[art->preview_layout[y * 160 + x]];
    if (view.scene == XTR_SCENE_MENU)
        xtr_menu_draw_buttons(view.overlay, frame, art->buttons, art->small_buttons, backdrop.palette);
    xtr_menu_draw_text(view.overlay, frame, art->font, palette);
}
