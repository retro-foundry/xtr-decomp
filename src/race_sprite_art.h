#ifndef XTR_RACE_SPRITE_ART_H
#define XTR_RACE_SPRITE_ART_H

#include "race_scene.h"
#include "race_sprite_view.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *context;
    uint8_t (*byte)(void *context, uint32_t address);
    uint16_t (*word)(void *context, uint32_t address);
    uint32_t (*longword)(void *context, uint32_t address);
} XtrSpriteArtReader;

typedef struct {
    uint32_t bearing_frames, car_styles, finish_frames, effect_library, external_graphics;
    uint32_t camera;
    bool extra_view, blink_phase;
    uint32_t course;
} XtrSpriteArtBanks;

typedef enum { XTR_ART_SKIP, XTR_ART_DRAW, XTR_ART_INVALID_FRAME } XtrSpriteArtStatus;

typedef struct {
    XtrSpritePose pose;
    uint32_t pixels;
    XtrSpriteArtStatus status;
} XtrSpriteArt;

XtrSpriteArt xtr_race_sprite_art(XtrSpriteArtReader memory, XtrSpriteArtBanks banks, XtrSceneEntry entry);

#ifdef __cplusplus
}
#endif

#endif
