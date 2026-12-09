#include "race_art_files.h"

#include <stdio.h>

XtrArtFault xtr_race_art_load(const char *root, XtrRaceArt *art)
{
    uint8_t rgb[XTR_LIGHT_COLOURS * 3];
    const struct { const char *name; uint8_t *bytes; size_t size; } files[] = {
        {"race-hud.idx", art->hud, sizeof art->hud},
        {"race-countdown.idx", art->lights, sizeof art->lights},
        {"race-items.idx", art->items, sizeof art->items},
        {"race-countdown.rgb", rgb, sizeof rgb},
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; ++i) {
        const XtrFileStatus status = xtr_asset_read_exact(root, files[i].name, false, files[i].bytes, files[i].size);
        if (status != XTR_FILE_OK) {
            XtrArtFault fault = {.status = status};
            snprintf(fault.name, sizeof fault.name, "%s", files[i].name);
            return fault;
        }
    }
    xtr_race_present_light_palette(art, rgb);
    return (XtrArtFault){0};
}
