#include "race_scene.h"
#include "track_chunks.h"

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static uint32_t arithmetic_right(uint32_t value, unsigned shift)
{
    return (value >> shift) | ((0u - (value >> 31)) << (32 - shift));
}

static bool signed_less(uint32_t a, uint32_t b)
{
    return (a ^ UINT32_C(0x80000000)) < (b ^ UINT32_C(0x80000000));
}

XtrSceneMarkerAngles xtr_scene_marker_angles(uint16_t heading)
{
    uint16_t first = (uint16_t)(heading + 90);
    if (signed_word(first) >= 720) first -= 720;
    uint16_t second = (uint16_t)(first - 180);
    if (second & 0x8000u) second += 720;
    return (XtrSceneMarkerAngles){first, second};
}

XtrScenePoint xtr_scene_marker(XtrScenePoint car, XtrSceneBasis direction)
{
    const uint32_t x = arithmetic_right((uint32_t)(12 * signed_word(direction.x)), 14);
    const uint32_t z = arithmetic_right((uint32_t)(12 * signed_word(direction.z)), 14);
    return (XtrScenePoint){(uint16_t)(car.x + x), (uint16_t)(car.z + z)};
}

XtrScenePoint xtr_scene_effect_position(XtrScenePoint object, XtrScenePoint graphic_offset)
{
    const uint32_t x = arithmetic_right((uint32_t)signed_word(graphic_offset.x), 7);
    const uint32_t z = arithmetic_right((uint32_t)signed_word(graphic_offset.z), 7);
    return (XtrScenePoint){(uint16_t)(object.x + x), (uint16_t)(object.z + z)};
}

bool xtr_scene_project_range(XtrScenePoint camera, XtrSceneBasis basis, XtrScenePoint point,
                             bool car, XtrDrawDistance range, XtrSceneProjection *projected)
{
    const int32_t dx = signed_word((uint16_t)(point.x - camera.x));
    const int32_t dz = signed_word((uint16_t)(point.z - camera.z));
    const int32_t bx = signed_word(basis.x), bz = signed_word(basis.z);
    const uint32_t raw_depth = (uint32_t)(dx * bx) + (uint32_t)(dz * bz);
    /* The original signed dot-product thresholds are -1200 and -850 in
       world units, respectively. Only the far gate changes in long view. */
    const unsigned distance = range == XTR_DRAW_FULL ? XTR_TRACK_FAR_DEPTH :
        (car ? 1200u : 850u) * (range == XTR_DRAW_EXTENDED ? XTR_EXTENDED_DRAW_MULTIPLIER : 1u);
    const uint32_t cutoff = UINT32_C(0) - ((uint32_t)distance << 14);
    if (!signed_less(cutoff, raw_depth))
        return false;
    const uint16_t depth = (uint16_t)(arithmetic_right(raw_depth, 14) - 2u);
    if (signed_word(depth) >= -15)
        return false;
    const uint32_t raw_side = (uint32_t)(dx * bz) - (uint32_t)(dz * bx);
    *projected = (XtrSceneProjection){(uint16_t)(0u - depth), (uint16_t)arithmetic_right(raw_side, 14)};
    return true;
}

bool xtr_scene_project(XtrScenePoint camera, XtrSceneBasis basis, XtrScenePoint point,
                       bool car, XtrSceneProjection *projected)
{
    return xtr_scene_project_range(camera, basis, point, car, XTR_DRAW_ORIGINAL, projected);
}

XtrSceneSlot xtr_scene_slot(uint16_t x, bool camera_owner, uint32_t field, uint32_t due)
{
    if (!x) return XTR_SCENE_GAP;
    if (x < 0x8000u) return XTR_SCENE_PROJECT;
    if (x == 0xffffu) return XTR_SCENE_END;
    if (x == 0xfffeu) return camera_owner ? XTR_SCENE_PLACE_MARKER : XTR_SCENE_KEEP;
    return !signed_less(field, due) ? XTR_SCENE_WAKE_OBJECT : XTR_SCENE_KEEP;
}

static uint32_t order_key(XtrSceneEntry entry)
{
    return (uint32_t)entry.projection.depth << 16 | entry.projection.side;
}

void xtr_scene_sort(XtrSceneEntry *scene, size_t count)
{
    /* Back to front. The side word is the low half of the key, not a
     * separate signed comparison. Equal pairs keep their list order. */
    for (size_t i = 1; i < count; ++i) {
        const XtrSceneEntry entry = scene[i];
        const uint32_t key = order_key(entry);
        size_t j = i;
        while (j && signed_less(order_key(scene[j - 1]), key)) {
            scene[j] = scene[j - 1];
            --j;
        }
        scene[j] = entry;
    }
}
