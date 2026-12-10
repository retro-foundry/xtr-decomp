#include "race_extra_view.h"

enum {
    VIEW_ENABLED = 0,
    VIEW_SOURCE = 2, VIEW_MODE = 6, VIEW_PAN = 8, VIEW_DISTANCE = 10, VIEW_YAW_OFFSET = 12,
    VIEW_SOURCES = 0x8e1fd4, VIEW_POINT_COUNT = 0x8e1fd8, VIEW_REFRESH = 0x8e1544,
    DRIVER_COUNT = 0x8e1422, DRIVER_STRIDE = 0xe2, RANK_TABLE = 0x8e1efa, VIEW_DIRTY = 0x8e1476,
    CAMERA_WIDE_Y = 0x8e1432, CAMERA_STEP_Y = 0x8e1426,
    CAR_STEERING = 0x52, CAR_TRAVEL = 0x56, CAR_HEADING = 0x5c, CAR_X = 0x6c, CAR_Z = 0x70,
    CAR_CAMERA_PAN = 0x86, CAR_CAMERA_DISTANCE = 0x88, CAR_CAMERA_YAW = 0x8a, CAR_REAR_X = 0x8e, CAR_REAR_Z = 0x92,
    CAR_LAP = 0xa2, CAR_RANK = 0xaa, CHECKPOINTS = 0x8e1f9e,
};

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(uint8_t *p, uint32_t value)
{
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static void update_follow_view(XtrEffectMemory memory, const uint8_t *settings, const uint8_t *car,
                               uint8_t *record, XtrFollowView *view)
{
    uint16_t yaw = (uint16_t)(word(car + CAR_CAMERA_YAW) + word(settings + VIEW_YAW_OFFSET));
    if (yaw & 0x8000u) yaw = (uint16_t)(yaw + 720u);
    view->yaw = yaw;
    const uint16_t pan = (uint16_t)(word(car + CAR_CAMERA_PAN) + word(settings + VIEW_PAN));
    view->distance = (uint16_t)(word(car + CAR_CAMERA_DISTANCE) + word(settings + VIEW_DISTANCE));
    const uint32_t vectors = memory.vectors + (uint32_t)(2 * signed_word(yaw));
    view->x_vector = (uint32_t)(signed_word(word(span(memory, vectors, 2))) * signed_word(view->distance));
    view->z_vector = (uint32_t)(signed_word(word(span(memory, vectors + 0x168, 2))) * signed_word(view->distance));
    view->rear_x = longword(car + CAR_X) - view->x_vector;
    const uint32_t z = longword(car + CAR_Z);
    view->rear_z = z + view->z_vector;
    view->extend = view->rear_z < z;
    view->travel_heading = longword(car + CAR_TRAVEL);
    set_word(record + CAR_CAMERA_YAW, yaw);
    set_word(record + CAR_CAMERA_PAN, pan);
    set_word(record + CAR_CAMERA_DISTANCE, view->distance);
    set_long(record + CAR_REAR_X, view->rear_x);
    set_long(record + CAR_REAR_Z, view->rear_z);
    set_word(record + CAR_STEERING, word(car + CAR_STEERING));
    set_long(record + CAR_HEADING, longword(car + CAR_HEADING));
    set_long(record + CAR_TRAVEL, view->travel_heading);
}

static void score_camera_point(XtrEffectMemory memory, XtrTracksideView *view,
                               uint16_t point, uint16_t x, uint16_t z)
{
    const uint8_t *camera = span(memory, view->points + 4u * point, 4);
    const int32_t dx = signed_word((uint16_t)(word(camera) - x));
    const int32_t dz = signed_word((uint16_t)(word(camera + 2) - z));
    view->last_z_squared = (uint32_t)(dz * dz);
    view->last_distance = (uint32_t)(dx * dx) + view->last_z_squared;
    if ((view->best_distance ^ UINT32_C(0x80000000)) >= (view->last_distance ^ UINT32_C(0x80000000))) {
        view->point = point;
        view->best_distance = view->last_distance;
    }
}

static uint16_t read_angle(void *context, int32_t offset)
{
    const XtrEffectMemory *memory = context;
    return word(span(*memory, memory->angles + (uint32_t)offset, 2));
}

static bool update_trackside_view(XtrEffectMemory memory, uint16_t mode, const uint8_t *car,
                                  uint8_t *record, XtrTracksideView *view)
{
    view->count = word(span(memory, VIEW_POINT_COUNT, 2));
    if (view->count < 2 || view->count > 0x7ffe || (mode != 255 && mode >= view->count)) return false;
    view->points = longword(span(memory, VIEW_SOURCES, 4));
    const uint16_t x = word(car + CAR_X) >> 1, z = word(car + CAR_Z) >> 1;
    bool full_scan = mode == 255;
    if (!full_scan) {
        uint8_t *refresh = span(memory, VIEW_REFRESH, 2);
        const uint16_t timer = (uint16_t)(word(refresh) - 1u);
        full_scan = (timer & 0x8000u) != 0;
        set_word(refresh, full_scan ? 3 : timer);
    }

    /* A periodic full sweep goes backwards through the authored points.
     * Other fields visit current, previous, then next. The later point
     * wins an exact distance tie in either search. */
    view->best_distance = 0x7fffffffu;
    if (full_scan) {
        for (unsigned i = view->count; i-- > 0;)
            score_camera_point(memory, view, (uint16_t)i, x, z);
    } else {
        const uint16_t previous = mode ? (uint16_t)(mode - 1u) : (uint16_t)(view->count - 1u);
        unsigned next = (unsigned)previous + 2;
        if (next >= view->count) next -= view->count;
        score_camera_point(memory, view, mode, x, z);
        score_camera_point(memory, view, previous, x, z);
        score_camera_point(memory, view, (uint16_t)next, x, z);
    }
    set_word(span(memory, XTR_EXTRA_VIEW_CONFIG + VIEW_MODE, 2), view->point);
    const uint8_t *camera = span(memory, view->points + 4u * view->point, 4);
    view->x = word(camera);
    view->z = word(camera + 2);
    view->dx = (uint16_t)(x - view->x);
    view->dz = (uint16_t)(z - view->z);
    view->yaw = xtr_bearing_with_lookup(signed_word(view->dx), signed_word(view->dz), read_angle, &memory, &view->lookup);
    set_word(record + CAR_CAMERA_YAW, view->yaw);
    set_word(record + CAR_REAR_X, (uint16_t)(view->x * 2u));
    set_word(record + CAR_REAR_Z, (uint16_t)(view->z * 2u));
    return true;
}

bool xtr_update_extra_view(XtrEffectMemory memory, XtrExtraView *view)
{
    const uint8_t *settings = span(memory, XTR_EXTRA_VIEW_CONFIG, VIEW_YAW_OFFSET + 2);
    *view = (XtrExtraView){.source = longword(settings + VIEW_SOURCE), .mode = word(settings + VIEW_MODE)};
    const uint8_t *source = span(memory, view->source, CAR_RANK + 2);
    uint8_t *record = span(memory, XTR_EXTRA_VIEW_RECORD, CAR_RANK + 2);
    set_word(record + CAR_RANK, word(source + CAR_RANK));
    set_word(record + CAR_LAP, word(source + CAR_LAP));
    if (!(view->mode & 0x8000u)) return update_trackside_view(memory, view->mode, source, record, &view->trackside);
    update_follow_view(memory, settings, source, record, &view->follow);
    return true;
}

/* The original pause option and F3 step through off, fixed and tracking.
 * The last mode follows the authored trackside points, when available.
 * Reconfigure only the SDL view geometry, not the original display hardware. */
XtrCameraChange xtr_change_extra_view(XtrEffectMemory m, XtrCameraOption option, bool edge)
{
    uint8_t *const settings = span(m, XTR_EXTRA_VIEW_CONFIG, VIEW_YAW_OFFSET + 2);
    uint8_t *const camera = span(m, XTR_EXTRA_VIEW_RECORD, CAR_RANK + 2);
    const bool enabled = word(settings + VIEW_ENABLED) != 0;
    const bool fixed = (word(settings + VIEW_MODE) & 0x8000u) != 0;
    if (option == XTR_CAMERA_CYCLE) {
        if (!edge || word(span(m, XTR_RACE_LOCAL_VIEWS, 2)) == XTR_RACE_MAX_LOCAL_VIEWS)
            return XTR_CAMERA_UNCHANGED;
        if (enabled && fixed && signed_word(word(span(m, VIEW_POINT_COUNT, 2))) > 3) {
            set_word(settings + VIEW_MODE, 255);
            set_long(camera + CAR_REAR_X, 0);
            set_long(camera + CAR_REAR_Z, 0);
            set_long(camera + 0x82, 0);
            return XTR_CAMERA_UPDATED;
        }
        if (word(span(m, CAMERA_WIDE_Y, 2))) {
            set_word(span(m, CAMERA_WIDE_Y, 2), 0);
            set_word(span(m, CAMERA_STEP_Y, 2), 2);
        }
        if (!fixed) {
            set_word(settings + VIEW_MODE, UINT16_MAX);
            set_long(camera + 0x82, longword(settings + VIEW_SOURCE));
        }
        set_word(settings + VIEW_ENABLED, enabled ? 0 : 1);
        return XTR_CAMERA_RELAYOUT;
    }
    if (!enabled) return XTR_CAMERA_UNCHANGED;

    if (option == XTR_CAMERA_NEXT || option == XTR_CAMERA_PREVIOUS) {
        if (!edge) return XTR_CAMERA_UNCHANGED;
        const uint32_t source = longword(settings + VIEW_SOURCE);
        const uint16_t count = word(span(m, DRIVER_COUNT, 2));
        if (!count || count > 8 || source < XTR_PRIMARY_CAR ||
            source >= XTR_PRIMARY_CAR + count * DRIVER_STRIDE ||
            (source - XTR_PRIMARY_CAR) % DRIVER_STRIDE)
            return XTR_CAMERA_BAD_SOURCE;
        const int32_t rank = signed_word(word(span(m, source + CAR_RANK, 2)));
        if (rank < 1 || rank > count) return XTR_CAMERA_BAD_SOURCE;
        const unsigned next = (unsigned)(rank - 1 + (option == XTR_CAMERA_NEXT ? 1 : count - 1)) % count;
        const uint16_t car = word(span(m, RANK_TABLE + next * 4u, 2));
        if (!car || car > count) return XTR_CAMERA_BAD_SOURCE;
        const uint32_t target = XTR_PRIMARY_CAR + (car - 1u) * DRIVER_STRIDE;
        set_long(settings + VIEW_SOURCE, target);
        set_word(camera + 0xa4, UINT16_MAX);
        set_word(span(m, VIEW_DIRTY, 2), 1);
        if (fixed) set_long(camera + 0x82, target);
        else set_word(settings + VIEW_MODE, 255);
        return XTR_CAMERA_UPDATED;
    }
    if (!fixed) return XTR_CAMERA_UNCHANGED;

    int32_t yaw = signed_word(word(settings + VIEW_YAW_OFFSET));
    int32_t pan = signed_word(word(settings + VIEW_PAN));
    uint16_t distance = word(settings + VIEW_DISTANCE);
    switch (option) {
    case XTR_CAMERA_RESET:
        if (!edge) return XTR_CAMERA_UNCHANGED;
        yaw = yaw ? 0 : 360;
        pan = distance = 0;
        break;
    case XTR_CAMERA_ROTATE_LEFT:
        yaw -= 8;
        if (yaw <= -720) yaw += 720;
        break;
    case XTR_CAMERA_ROTATE_RIGHT:
        yaw += 8;
        if (yaw > 0) yaw -= 720;
        break;
    case XTR_CAMERA_ZOOM_IN:
        if (pan > -20) {
            pan -= 3;
            distance = (uint16_t)(distance - 24);
        }
        break;
    case XTR_CAMERA_ZOOM_OUT:
        if (pan < 250) {
            pan += 3;
            distance = (uint16_t)(distance + 24);
        }
        break;
    default: return XTR_CAMERA_UNCHANGED;
    }
    set_word(settings + VIEW_YAW_OFFSET, (uint16_t)yaw);
    set_word(settings + VIEW_PAN, (uint16_t)pan);
    set_word(settings + VIEW_DISTANCE, distance);
    return XTR_CAMERA_UPDATED;
}

uint16_t xtr_prepare_extra_view(XtrEffectMemory memory)
{
    /* $919a3e: four local views leave no room for the optional camera.
     * At smaller layouts prepare the dormant camera to follow car zero. */
    uint8_t *config = span(memory, XTR_EXTRA_VIEW_CONFIG, VIEW_YAW_OFFSET + 2);
    set_word(config, 0);
    const uint16_t views = word(span(memory, XTR_RACE_LOCAL_VIEWS, 2));
    if (views == XTR_RACE_MAX_LOCAL_VIEWS) return views;

    set_long(config + VIEW_SOURCE, XTR_PRIMARY_CAR);
    set_word(config + VIEW_MODE, UINT16_MAX);
    set_word(config + VIEW_PAN, 0);
    set_word(config + VIEW_DISTANCE, 0);
    set_word(config + VIEW_YAW_OFFSET, 0);
    const uint8_t *driver = span(memory, XTR_PRIMARY_CAR, CAR_RANK + 2);
    uint8_t *camera = span(memory, XTR_EXTRA_VIEW_RECORD, CAR_RANK + 2);
    set_long(camera + 0x16, 0x9032b2);
    set_long(camera + 0x82, XTR_PRIMARY_CAR);
    set_word(camera + CAR_RANK, word(driver + CAR_RANK));
    set_word(camera + CAR_CAMERA_PAN, word(driver + CAR_CAMERA_PAN));
    set_word(camera + CAR_CAMERA_DISTANCE, word(driver + CAR_CAMERA_DISTANCE));
    set_long(camera + CAR_CAMERA_YAW, longword(driver + CAR_CAMERA_YAW));
    set_long(camera + CAR_REAR_X, longword(driver + CAR_REAR_X));
    set_long(camera + CAR_REAR_Z, longword(driver + CAR_REAR_Z));
    set_word(camera + CAR_STEERING, word(driver + CAR_STEERING));
    set_long(camera + CAR_HEADING, longword(driver + CAR_HEADING));
    set_long(camera + CAR_TRAVEL, longword(driver + CAR_TRAVEL));
    return views;
}

bool xtr_extra_view_enabled(XtrEffectMemory memory)
{
    return word(span(memory, XTR_EXTRA_VIEW_CONFIG, 2)) != 0;
}

uint16_t xtr_race_checkpoint_count(XtrEffectMemory memory)
{
    return word(span(memory, CHECKPOINTS, 2));
}
