#ifndef XTR_MENU_PRESENT_H
#define XTR_MENU_PRESENT_H

#include "driver_art.h"
#include "menu_art.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_SCENE_TITLE, XTR_SCENE_MENU, XTR_SCENE_DRIVER, XTR_SCENE_PICKER, XTR_SCENE_PREVIEW,
    XTR_SCENE_RESULTS, XTR_SCENE_GAME_OVER, XTR_SCENE_LAP_RECORD, XTR_SCENE_CUP_AWARD,
    XTR_SCENE_SEASON_GARAGE, XTR_SCENE_BONUS,
} XtrMenuScene;

typedef struct { const uint8_t *pixels; const uint32_t *palette; } XtrMenuBackdrop;

typedef struct {
    XtrMenuBackdrop title, menu, driver, preview, award, bonus;
    XtrDriverArt drivers;
    const uint8_t *preview_box, *preview_world, *preview_layout;
    const uint8_t *sponsor, *game_over, *lap_record, *cup_positions, *controls;
    const uint32_t *game_over_palette;
    const uint8_t *font, *buttons, *small_buttons;
} XtrMenuSceneArt;

typedef struct {
    XtrMenuScene scene;
    const XtrMenuOverlay *overlay;
    const XtrDriverGrid *grid;
    unsigned season_driver, award_place, control_icon;
} XtrMenuSceneView;

void xtr_menu_unpack_palette(uint32_t palette[XTR_MENU_PALETTE_COLORS],
                             const uint8_t rgb[XTR_MENU_PALETTE_COLORS * 3]);
void xtr_menu_present(uint32_t frame[XTR_MENU_PIXELS], const XtrMenuSceneArt *art, XtrMenuSceneView view);

#ifdef __cplusplus
}
#endif
#endif
