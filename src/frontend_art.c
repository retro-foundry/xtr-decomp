#include "frontend_art.h"
#include "front_assets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t pixels[XTR_MENU_PIXELS];
    uint32_t palette[XTR_MENU_PALETTE_COLORS];
} Backdrop;

struct XtrFrontendArt {
    char *root;
    Backdrop title, menu, driver, preview, award, bonus;
    uint8_t portrait[XTR_DRIVER_PORTRAIT_BYTES], vehicle[XTR_DRIVER_VEHICLE_BYTES], name[XTR_DRIVER_NAME_BYTES];
    uint8_t markers[XTR_DRIVER_MARKER_BYTES], inactive[XTR_DRIVER_PANEL_BYTES], confirmed[XTR_DRIVER_PANEL_BYTES];
    uint8_t preview_box[224 * 35], world[160 * 100], layout[160 * 160];
    uint8_t sponsor[80 * 65], game_over[192 * 95], lap_record[192 * 133], cup_positions[3 * 128 * 68];
    uint32_t game_over_palette[XTR_MENU_PALETTE_COLORS];
    uint8_t font[XTR_MENU_FONT_BYTES], buttons[XTR_MENU_BUTTON_ART_BYTES], small_buttons[XTR_MENU_SMALL_BUTTON_ART_BYTES];
    uint8_t controls[4 * 32 * 24];
    char last_layout[XTR_FRONT_ASSET_NAME];
    XtrMenuOverlay overlay;
    XtrMenuScene scene;
    unsigned place, season_driver, controls_icon;
    bool has_world, has_layout, last_layout_ready, award_loaded, bonus_loaded, controls_loaded;
};

static XtrArtFault read_art(const XtrFrontendArt *art, const char *name, bool fold, uint8_t *bytes, size_t size)
{
    XtrArtFault fault = {.status = xtr_asset_read_exact(art->root, name, fold, bytes, size)};
    if (fault.status != XTR_FILE_OK) snprintf(fault.name, sizeof fault.name, "%s", name);
    return fault;
}

static XtrArtFault palette(const XtrFrontendArt *art, const char *name, uint32_t *out)
{
    uint8_t rgb[XTR_MENU_PALETTE_COLORS * 3];
    const XtrArtFault fault = read_art(art, name, false, rgb, sizeof rgb);
    if (fault.status == XTR_FILE_OK) xtr_menu_unpack_palette(out, rgb);
    return fault;
}

static XtrArtFault backdrop(const XtrFrontendArt *art, Backdrop *out, const char *indices, const char *rgb)
{
    const XtrArtFault fault = read_art(art, indices, false, out->pixels, sizeof out->pixels);
    return fault.status == XTR_FILE_OK ? palette(art, rgb, out->palette) : fault;
}

XtrArtFault xtr_frontend_art_open(XtrFrontendArt **out, const char *root)
{
    *out = NULL;
    XtrFrontendArt *art = calloc(1, sizeof *art);
    if (!art) return (XtrArtFault){.status = XTR_FILE_NO_MEMORY};
    art->root = malloc(strlen(root) + 1);
    if (!art->root) { free(art); return (XtrArtFault){.status = XTR_FILE_NO_MEMORY}; }
    strcpy(art->root, root);
    XtrArtFault fault;
    const struct { const char *name; uint8_t *bytes; size_t size; } files[] = {
        {"driver_portrait.idx", art->portrait, sizeof art->portrait},
        {"driver_vehicle.idx", art->vehicle, sizeof art->vehicle},
        {"driver_name.idx", art->name, sizeof art->name},
        {"driver_markers.idx", art->markers, sizeof art->markers},
        {"driver_inactive.idx", art->inactive, sizeof art->inactive},
        {"driver_confirmed.idx", art->confirmed, sizeof art->confirmed},
        {"preview_box.idx", art->preview_box, sizeof art->preview_box},
        {"font.idx", art->font, sizeof art->font},
        {"buttons.idx", art->buttons, sizeof art->buttons},
        {"small_buttons.idx", art->small_buttons, sizeof art->small_buttons},
    };
    for (unsigned i = 0; i < 6; ++i) {
        fault = read_art(art, files[i].name, false, files[i].bytes, files[i].size);
        if (fault.status != XTR_FILE_OK) goto fail;
    }
    const struct { const char *indices, *rgb; Backdrop *target; } scenes[] = {
        {"title.idx", "title.rgb", &art->title}, {"menu.idx", "menu.rgb", &art->menu},
        {"driver.idx", "driver.rgb", &art->driver}, {"track_loading.idx", "track_loading.rgb", &art->preview},
    };
    for (size_t i = 0; i < sizeof scenes / sizeof *scenes; ++i) {
        fault = backdrop(art, scenes[i].target, scenes[i].indices, scenes[i].rgb);
        if (fault.status != XTR_FILE_OK) goto fail;
    }
    for (size_t i = 6; i < sizeof files / sizeof *files; ++i) {
        fault = read_art(art, files[i].name, false, files[i].bytes, files[i].size);
        if (fault.status != XTR_FILE_OK) goto fail;
    }
    *out = art;
    return (XtrArtFault){0};
fail:
    xtr_frontend_art_close(art);
    return fault;
}

void xtr_frontend_art_close(XtrFrontendArt *art)
{
    if (art) free(art->root);
    free(art);
}

void xtr_frontend_art_background(XtrFrontendArt *art, XtrMenuScene scene)
{
    art->scene = scene;
    art->overlay = (XtrMenuOverlay){.hidden_buttons = art->overlay.hidden_buttons};
    art->has_world = art->has_layout = art->last_layout_ready = false;
    art->last_layout[0] = 0;
    art->controls_icon = 0;
}

XtrMenuScene xtr_frontend_art_scene(const XtrFrontendArt *art) { return art->scene; }

static XtrArtFault preview_panel(XtrFrontendArt *art, const char *asset, bool layout, bool *ready)
{
    const char *prefix = layout ? "Layouts" : "Worlds";
    const size_t n = strlen(prefix);
    *ready = false;
    if (strncmp(asset, prefix, n) || (asset[n] != '/' && asset[n] != '\\')) return (XtrArtFault){0};
    const char *name = asset + n + 1;
    if (!*name || strpbrk(name, "/\\")) return (XtrArtFault){0};
    if (layout && !strcmp(name, "Toxic_Refinery_3*.raw")) name = "Toxic_Refinery_3_.raw";
    char path[128];
    const int length = snprintf(path, sizeof path, "%s/%s.idx", layout ? "layouts" : "worlds", name);
    if (length < 0 || (size_t)length >= sizeof path) return (XtrArtFault){0};
    const XtrArtFault fault = read_art(art, path, true, layout ? art->layout : art->world,
                                      layout ? sizeof art->layout : sizeof art->world);
    *ready = fault.status == XTR_FILE_OK;
    return fault.status == XTR_FILE_ABSENT || fault.status == XTR_FILE_INVALID_PATH ? (XtrArtFault){0} : fault;
}

XtrArtFault xtr_frontend_art_preview(XtrFrontendArt *art, const char *asset, bool layout, bool *ready)
{
    if (!layout) {
        const XtrArtFault fault = preview_panel(art, asset, false, ready);
        if (fault.status == XTR_FILE_OK) art->has_world = *ready;
        return fault;
    }
    /* Help can ask on every field. Retain a previous map across a missing replacement. */
    if (strcmp(asset, art->last_layout)) {
        const size_t bytes = strlen(asset) + 1;
        if (bytes > sizeof art->last_layout) return (XtrArtFault){.reason = "Invalid original layout art name"};
        memcpy(art->last_layout, asset, bytes);
        const XtrArtFault fault = preview_panel(art, asset, true, &art->last_layout_ready);
        if (fault.status != XTR_FILE_OK) return fault;
        art->has_layout |= art->last_layout_ready;
    }
    *ready = art->last_layout_ready;
    return (XtrArtFault){0};
}

XtrArtFault xtr_frontend_art_control_icon(XtrFrontendArt *art, unsigned image)
{
    if (image >= 4) return (XtrArtFault){.reason = "Invalid original controller diagram"};
    if (!art->controls_loaded) {
        const XtrArtFault fault = read_art(art, "controls.idx", false, art->controls, sizeof art->controls);
        if (fault.status != XTR_FILE_OK) return fault;
        art->controls_loaded = true;
    }
    art->controls_icon = image + 1;
    return (XtrArtFault){0};
}

void xtr_frontend_art_clear_icon(XtrFrontendArt *art) { art->controls_icon = 0; }
void xtr_frontend_art_clear_text(XtrFrontendArt *art) { xtr_menu_clear_text(&art->overlay); }

XtrArtFault xtr_frontend_art_panel(XtrFrontendArt *art, XtrMenuPanelArt panel, unsigned variant)
{
    XtrArtFault fault = {0};
    switch (panel) {
    case XTR_PANEL_MENU_BACKGROUND: xtr_frontend_art_background(art, XTR_SCENE_MENU); break;
    case XTR_PANEL_CLEAR_TEXT: xtr_frontend_art_clear_text(art); break;
    case XTR_PANEL_SPONSOR:
        fault = read_art(art, "silltunna.idx", false, art->sponsor, sizeof art->sponsor);
        if (fault.status == XTR_FILE_OK) art->scene = XTR_SCENE_RESULTS;
        break;
    case XTR_PANEL_LAP_RECORD:
        fault = read_art(art, "lap_record.idx", false, art->lap_record, sizeof art->lap_record);
        if (fault.status == XTR_FILE_OK) art->scene = XTR_SCENE_LAP_RECORD;
        break;
    case XTR_PANEL_GAME_OVER:
        fault = read_art(art, "game_over.idx", false, art->game_over, sizeof art->game_over);
        if (fault.status != XTR_FILE_OK) return fault;
        fault = palette(art, "game_over.rgb", art->game_over_palette);
        if (fault.status == XTR_FILE_OK) art->scene = XTR_SCENE_GAME_OVER;
        break;
    case XTR_PANEL_CUP_AWARD:
        if (!art->award_loaded) {
            fault = backdrop(art, &art->award, "cup_award.idx", "cup_award.rgb");
            if (fault.status != XTR_FILE_OK) return fault;
            fault = read_art(art, "cup_positions.idx", false, art->cup_positions, sizeof art->cup_positions);
            if (fault.status != XTR_FILE_OK) return fault;
            art->award_loaded = true;
        }
        art->place = 0;
        xtr_frontend_art_background(art, XTR_SCENE_CUP_AWARD);
        break;
    case XTR_PANEL_BONUS:
        if (!art->bonus_loaded) {
            fault = backdrop(art, &art->bonus, "bonus.idx", "bonus.rgb");
            if (fault.status != XTR_FILE_OK) return fault;
            art->bonus_loaded = true;
        }
        xtr_frontend_art_background(art, XTR_SCENE_BONUS);
        break;
    case XTR_PANEL_AWARD_PLACE:
        if (art->scene != XTR_SCENE_CUP_AWARD || variant >= 3)
            return (XtrArtFault){.reason = "Invalid original cup finish position"};
        art->place = variant + 1;
        break;
    case XTR_PANEL_GARAGE_DRIVER:
        if (variant >= 8) return (XtrArtFault){.reason = "Invalid original Season garage driver"};
        art->season_driver = variant;
        art->scene = XTR_SCENE_SEASON_GARAGE;
        break;
    }
    return fault;
}

bool xtr_frontend_art_glyph(XtrFrontendArt *art, unsigned ch, unsigned col, unsigned row, unsigned style)
{
    return xtr_menu_put_glyph(&art->overlay, ch, col, row, style);
}

bool xtr_frontend_art_buttons(XtrFrontendArt *art, unsigned selected, unsigned mode)
{
    return xtr_menu_select_button(&art->overlay, selected, mode);
}

void xtr_frontend_art_hide_button(XtrFrontendArt *art, unsigned button)
{
    if (button < XTR_MENU_BUTTONS)
        art->overlay.hidden_buttons |= (uint8_t)(1u << button);
}

unsigned xtr_frontend_art_cup_place(const XtrFrontendArt *art)
{
    return art->scene == XTR_SCENE_CUP_AWARD ? art->place : 0;
}

static XtrMenuBackdrop view(const Backdrop *b) { return (XtrMenuBackdrop){b->pixels, b->palette}; }

void xtr_frontend_art_compose(const XtrFrontendArt *art, uint32_t screen[XTR_MENU_PIXELS], const XtrDriverGrid *grid)
{
    const XtrMenuSceneArt sources = {
        view(&art->title), view(&art->menu), view(&art->driver), view(&art->preview), view(&art->award), view(&art->bonus),
        {art->portrait, art->vehicle, art->name, art->markers, art->inactive, art->confirmed},
        art->preview_box, art->has_world ? art->world : NULL, art->has_layout ? art->layout : NULL,
        art->sponsor, art->game_over, art->lap_record, art->cup_positions, art->controls,
        art->game_over_palette, art->font, art->buttons, art->small_buttons
    };
    xtr_menu_present(screen, &sources, (XtrMenuSceneView){art->scene, &art->overlay, grid,
                     art->season_driver, art->place, art->controls_icon});
}
