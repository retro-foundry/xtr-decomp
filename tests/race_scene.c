#include "race_scene.h"

#include <stdio.h>
#include <stdlib.h>

static void expect(bool pass, const char *what)
{
    if (!pass) {
        fprintf(stderr, "race scene %s differs\n", what);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const XtrSceneMarkerAngles angles = xtr_scene_marker_angles(680);
    expect(angles.first == 50 && angles.second == 590, "wrapped marker bearings");
    const XtrScenePoint marker = xtr_scene_marker((XtrScenePoint){5, 20},
                                                  (XtrSceneBasis){(uint16_t)-10000, 16384});
    expect(marker.x == 65533 && marker.z == 32, "marker position truncation");
    const XtrScenePoint effect = xtr_scene_effect_position((XtrScenePoint){2, 4},
                                                           (XtrScenePoint){(uint16_t)-129, 255});
    expect(effect.x == 0 && effect.z == 5, "graphic anchor");

    const XtrScenePoint camera = {1400, 200};
    const XtrSceneBasis basis = {16384, 0};
    XtrSceneProjection projected;
    expect(xtr_scene_project(camera, basis, (XtrScenePoint){1386, 220}, false, &projected) &&
           projected.depth == 16 && projected.side == (uint16_t)-20, "near visible edge");
    expect(!xtr_scene_project(camera, basis, (XtrScenePoint){1387, 200}, false, &projected) &&
           !xtr_scene_project(camera, basis, (XtrScenePoint){1401, 200}, true, &projected),
           "near and behind clipping");
    expect(xtr_scene_project(camera, basis, (XtrScenePoint){550, 200}, true, &projected) &&
           !xtr_scene_project(camera, basis, (XtrScenePoint){550, 200}, false, &projected) &&
           !xtr_scene_project(camera, basis, (XtrScenePoint){200, 200}, true, &projected), "far clip ranges");
    const XtrScenePoint far_camera = {4000, 200};
    expect(xtr_scene_project_range(far_camera, basis, (XtrScenePoint){3150, 200}, false, XTR_DRAW_EXTENDED, &projected) &&
           projected.depth == 852 &&
           xtr_scene_project_range(far_camera, basis, (XtrScenePoint){2800, 200}, true, XTR_DRAW_EXTENDED, &projected) &&
           projected.depth == 1202 &&
           !xtr_scene_project_range(far_camera, basis, (XtrScenePoint){2300, 200}, false, XTR_DRAW_EXTENDED, &projected) &&
           !xtr_scene_project_range(far_camera, basis, (XtrScenePoint){1600, 200}, true, XTR_DRAW_EXTENDED, &projected) &&
           !xtr_scene_project_range(far_camera, basis, (XtrScenePoint){3987, 200}, true, XTR_DRAW_EXTENDED, &projected) &&
           !xtr_scene_project_range(far_camera, basis, (XtrScenePoint){4001, 200}, true, XTR_DRAW_EXTENDED, &projected),
           "double far range respects near and rear clipping");
    const XtrScenePoint far_corner = {8191, 6143}, near_corner = {1, 1};
    const XtrSceneBasis diagonal = {13107, 9830};
    expect(xtr_scene_project_range(far_corner, diagonal, near_corner, false, XTR_DRAW_FULL, &projected) &&
           projected.depth > 10200 &&
           xtr_scene_project_range(far_corner, diagonal, near_corner, true, XTR_DRAW_FULL, &projected) &&
           !xtr_scene_project_range(near_corner, diagonal, far_corner, true, XTR_DRAW_FULL, &projected),
           "full view projects the opposite map corner and still rejects behind the camera");

    expect(xtr_scene_slot(0, true, 0, 0) == XTR_SCENE_GAP &&
           xtr_scene_slot(0xffffu, true, 0, 0) == XTR_SCENE_END &&
           xtr_scene_slot(1, false, 0, 0) == XTR_SCENE_PROJECT, "list traversal");
    expect(xtr_scene_slot(0xfffeu, false, 0, 0) == XTR_SCENE_KEEP &&
           xtr_scene_slot(0xfffeu, true, 0, 0) == XTR_SCENE_PLACE_MARKER, "view marker ownership");
    expect(xtr_scene_slot(0xfffdu, false, 10, 11) == XTR_SCENE_KEEP &&
           xtr_scene_slot(0xfffdu, false, 11, 11) == XTR_SCENE_WAKE_OBJECT &&
           xtr_scene_slot(0xfffdu, false, 0, UINT32_MAX) == XTR_SCENE_WAKE_OBJECT, "signed activation field");

    XtrSceneEntry scene[] = {
        {1, {17, 1}}, {2, {65, 0xffffu}}, {3, {17, 3}}, {4, {65, 0xffffu}}, {5, {65, 0}}
    };
    const uint32_t order[] = {2, 4, 5, 3, 1};
    xtr_scene_sort(scene, sizeof scene / sizeof *scene);
    for (unsigned i = 0; i < sizeof scene / sizeof *scene; ++i)
        expect(scene[i].object == order[i], "stable packed depth order");
    return EXIT_SUCCESS;
}
