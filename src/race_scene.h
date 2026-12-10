#ifndef XTR_RACE_SCENE_H
#define XTR_RACE_SCENE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "race_canvas.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint16_t x, z; } XtrScenePoint;
typedef struct { uint16_t x, z; } XtrSceneBasis;
typedef struct { uint16_t first, second; } XtrSceneMarkerAngles;
typedef struct { uint16_t depth, side; } XtrSceneProjection;
typedef struct { uint32_t object; XtrSceneProjection projection; } XtrSceneEntry;

typedef enum {
    XTR_SCENE_GAP, XTR_SCENE_END, XTR_SCENE_PROJECT, XTR_SCENE_KEEP,
    XTR_SCENE_PLACE_MARKER, XTR_SCENE_WAKE_OBJECT
} XtrSceneSlot;

XtrSceneMarkerAngles xtr_scene_marker_angles(uint16_t heading);
XtrScenePoint xtr_scene_marker(XtrScenePoint car, XtrSceneBasis direction);
XtrScenePoint xtr_scene_effect_position(XtrScenePoint object, XtrScenePoint graphic_offset);
bool xtr_scene_project(XtrScenePoint camera, XtrSceneBasis basis, XtrScenePoint point,
                       bool car, XtrSceneProjection *projected);
bool xtr_scene_project_range(XtrScenePoint camera, XtrSceneBasis basis, XtrScenePoint point,
                             bool car, XtrDrawDistance, XtrSceneProjection *projected);
XtrSceneSlot xtr_scene_slot(uint16_t x, bool camera_owner, uint32_t field, uint32_t due);
void xtr_scene_sort(XtrSceneEntry *scene, size_t count);

#ifdef __cplusplus
}
#endif

#endif
