#include "race_sprite_view.h"

#include <stdio.h>
#include <stdlib.h>

static void expect(bool pass, const char *what)
{
    if (!pass) {
        fprintf(stderr, "sprite projection %s differs\n", what);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const XtrSpriteView view = {320, 209, 0, 47, 0, true, true};
    const XtrSpritePose object = {20, 20, 100, 0, 0, 0, false, false};
    XtrSpritePlacement dst = xtr_project_sprite(view, object);
    expect(dst.visibility == XTR_SPRITE_VISIBLE && dst.x == 142 && dst.y == 44 && dst.dirty_bottom == 60 &&
           dst.blit.columns == 36 && dst.blit.rows == 17 &&
           dst.blit.column_step == 36408 && dst.blit.column_phase == 0 &&
           dst.blit.row_step == 0x1e1e0001u && dst.blit.row_phase == 0 && dst.blit.row_carry,
           "tall double-width object");

    XtrSpriteView clipped_view = view;
    clipped_view.vertical_origin = 1;
    XtrSpritePose clipped = object;
    clipped.side = (uint16_t)-117;
    clipped.mirror = true;
    dst = xtr_project_sprite(clipped_view, clipped);
    expect(dst.visibility == XTR_SPRITE_VISIBLE && dst.x == 0 && dst.y == 0 && dst.dirty_bottom == 14 &&
           dst.blit.columns == 29 && dst.blit.rows == 15 && dst.blit.column_phase == 254856 &&
           dst.blit.row_phase == 0x3c3c0002u && dst.blit.row_carry && dst.blit.mirror, "top-left crop and mirror");

    XtrSpritePose car = object;
    car.car = true;
    car.elevation = (uint16_t)-10;
    dst = xtr_project_sprite(view, car);
    expect(dst.visibility == XTR_SPRITE_VISIBLE && dst.x == 142 && dst.y == 44 && dst.dirty_bottom == 60 &&
           dst.blit.rows == 8 && dst.blit.row_phase == 0x0f0e000au, "submerged car crop");
    car.elevation = (uint16_t)-48;
    dst = xtr_project_sprite(view, car);
    expect(dst.visibility == XTR_SPRITE_HIDDEN && dst.dirty_bottom == 60, "submerged car expands dirty band");

    clipped_view = (XtrSpriteView){320, 209, 0, 47, 70, false, false};
    clipped = object;
    clipped.elevation = 32;
    dst = xtr_project_sprite(clipped_view, clipped);
    expect(dst.visibility == XTR_SPRITE_VISIBLE && dst.x == 151 && dst.y == 55 &&
           dst.dirty_bottom == 70 && dst.blit.columns == 18 && dst.blit.rows == 8 &&
           dst.blit.column_step == 72817 && dst.blit.row_step == 0x60000002u, "short view keeps dirty band");
    clipped.side = (uint16_t)-500;
    dst = xtr_project_sprite(clipped_view, clipped);
    expect(dst.visibility == XTR_SPRITE_HIDDEN && dst.dirty_bottom == 70, "fully horizontal crop");
    return EXIT_SUCCESS;
}
