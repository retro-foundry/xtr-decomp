#ifndef XTR_RACE_SPRITE_VIEW_H
#define XTR_RACE_SPRITE_VIEW_H

#include "race_sprite.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t width, height, ground_height, vertical_origin, dirty_bottom;
    bool tall, double_width;
    uint16_t source_rows;
    unsigned x_scale;
} XtrSpriteView;

typedef struct {
    uint16_t width, height, depth, side, elevation, scale_bias;
    bool car, mirror;
} XtrSpritePose;

typedef enum {
    XTR_SPRITE_HIDDEN, XTR_SPRITE_VISIBLE, XTR_SPRITE_INVALID_PROJECTION
} XtrSpriteVisibility;

typedef struct {
    XtrSpriteBlit blit;
    uint16_t x, y, dirty_bottom;
    XtrSpriteVisibility visibility;
} XtrSpritePlacement;

XtrSpritePlacement xtr_project_sprite(XtrSpriteView view, XtrSpritePose sprite);
XtrSpritePlacement xtr_project_wide_sprite(XtrSpriteView view, XtrSpritePose sprite);

#ifdef __cplusplus
}
#endif

#endif
