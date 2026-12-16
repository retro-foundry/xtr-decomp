#include "race_render_live.h"
#include "frame_memory.h"
#include "chunky_frame.h"
#include "race_display_config.h"
#include "race_extra_view.h"
#include "race_projectile_pool.h"
#include "race_ram.h"
#include "race_raster.h"
#include "race_sprite_art.h"
#include "race_view_pose.h"
#include "track_chunks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ROSTER = 0x8e16da, CAR_STRIDE = 0xe2, CAR_COUNT = 0x8e1422, EXTRA_CAR = 0x8e1dea, EXTRA_ENABLED = 0x8e1ecc,
    RACE_FIELD = 0x8e14b6, DRAWN_FIELD = 0x8e14ba, VIEW_FIELD = 0x8e14be,
    VIEW_WIDTH = 0x8e1428, VIEW_HEIGHT = 0x8e142a, VIEW_DENSE = 0x8e1430, VIEW_TALL = 0x8e1432,
    VIEW_GROUND_HEIGHT = 0x8e1436, VIEW_ORIGIN = 0x8e1438, HIDE_PANORAMA = 0x8e143a, ACTIVE_PROFILE = 0x8df6e4,
    DRAWING_BANK = 0x902344, VIEW_CURSOR = 0x8e1510, VIEW_STRIDE = 0x8e1514, ACTIVE_VIEW = 0x8e141e,
    LINK_ORDER = 0x8e1416, LINK_FIRST_COUNT = 0x8e1418, LOCAL_VIEWS = 0x8e141c, LAST_VIEW = 0x8e14d4,
    ACTIVE_CAMERA = 0x8e14d6, ROAD_ROWS = 0x8e14da, SKY_ROWS = 0x8e14dc, DIRTY_BOTTOM = 0x8e14e2,
    PAUSE_STATE = 0x8e151c,
    ACTIVE_COURSE = 0x8e1fa2, PANORAMA_PIXELS = 0x8e1fc6, COLUMN_STEPS = 0x911a7a, ROAD_TILE_TABLE = 0x8e1fa6, ROW_DEPTHS = 0x8e4170,
    EFFECT_LIST = 0x902352, EFFECT_LAST = 0x9047e8, PRIMARY_OBJECTS = 0x9047ea, PRIMARY_LAST = 0x9047e4,
    TRANSIENT_OBJECTS = 0x9047ee, TRANSIENT_LAST = 0x9047e6, OWNED_MODE = 0x8dfa70, OWNED_LISTS = 0x9032d4,
    MARKER_FIRST = 0x911a7e, MARKER_SECOND = 0x911a82, MARKER_OWNER = 0x911a86, LEGACY_DISPLAY = 0xdff000,
};

static uint8_t *span(XtrEffectMemory m, uint32_t at, uint32_t size)
{
    return xtr_ram_span(m, at, size);
}

typedef struct {
    uint8_t *pixels;
    uint16_t width, height;
    bool linear;
    uint16_t output_height, road_rows;
    unsigned samples;
    XtrDrawDistance distance;
    /* An interpolated draw targets host pixels and never edits game memory. */
    const XtrRaceMotion *motion;
    uint16_t pitch;
    uint16_t *clear_sky_rows;
    XtrRaceRgb *rgb;
} Target;

static const XtrRaceMotionPose *motion_pose(const XtrRaceMotion *motion, uint32_t car)
{
    if (!motion || car < ROSTER || car > EXTRA_CAR || (car - ROSTER) % CAR_STRIDE) return NULL;
    const unsigned i = (car - ROSTER) / CAR_STRIDE;
    return i < motion->cars || (i == XTR_RACE_POSE_EXTRA && motion->extra) ? &motion->pose[i] : NULL;
}

static uint16_t view_yaw(XtrEffectMemory m, Target dest, uint32_t camera)
{
    const XtrRaceMotionPose *pose = motion_pose(dest.motion, camera);
    return pose ? pose->yaw : xtr_ram_read16(m, camera + 0x8c);
}

static XtrScenePoint view_origin(XtrEffectMemory m, Target dest, uint32_t camera)
{
    const XtrRaceMotionPose *pose = motion_pose(dest.motion, camera);
    if (pose) return (XtrScenePoint){pose->camera_x >> 17, pose->camera_z >> 17};
    return (XtrScenePoint){xtr_ram_read16(m, camera + 0x96), xtr_ram_read16(m, camera + 0x98)};
}

static void finish_callback(XtrCallbackState *f, XtrEffectMemory m)
{
    f->a[6] = LEGACY_DISPLAY;
    f->pc = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
}

void xtr_race_renderer_release(XtrRaceRenderer *r)
{
    xtr_frame_free(r->scene);
    xtr_frame_free(r->wide_pixels);
    xtr_frame_free(r->road.depths);
    xtr_frame_free(r->panorama.rows);
    xtr_road_free_colours(r->road_colours);
    *r = (XtrRaceRenderer){0};
}

bool xtr_race_configure_canvas(XtrRaceRenderer *r, unsigned columns, unsigned rows)
{
    /* A sampled canvas divides its physical rows among the cameras. The
       classic wide lanes may each use up to the original 256 rows. */
    size_t bytes = 0;
    if (rows) bytes = xtr_cache_pitch(columns) * rows;
    else if (columns > XTR_CHUNKY_WIDTH) bytes = xtr_cache_pitch(columns) * XTR_CHUNKY_HEIGHT * 4u;
    if (rows > r->road.capacity) {
        const size_t row_bytes = sizeof(XtrProjectionRow) + sizeof(XtrRoadLine);
        if (rows > SIZE_MAX / row_bytes) return false;
        XtrProjectionRow *depths = xtr_frame_alloc((size_t)rows * row_bytes);
        if (!depths) return false;
        xtr_frame_free(r->road.depths);
        r->road = (XtrSampledRoad){.depths = depths, .lines = (void *)(depths + rows), .capacity = rows};
    }
    if (bytes > r->wide_capacity) {
        uint8_t *next = xtr_frame_alloc(bytes);
        if (!next) return false;
        if (r->canvas.pixels) {
            /* Keep the held frame valid until a resized view is published. */
            memcpy(next, r->canvas.pixels, (size_t)xtr_race_canvas_pitch(&r->canvas) * r->canvas.rows * r->canvas.count);
            r->canvas.pixels = next;
        }
        xtr_frame_free(r->wide_pixels);
        r->wide_pixels = next;
        r->wide_capacity = bytes;
    }
    r->output_width = (uint16_t)columns;
    r->output_height = (uint16_t)rows;
    return true;
}

bool xtr_race_reserve_scene(XtrRaceRenderer *r, XtrEffectMemory m)
{
    /* A view can see the whole authored object bank, both effect pools,
       all cars and every driver's dust list. Reserve before rasterizing. */
    const size_t capacity = xtr_ram_read16(m, xtr_ram_read32(m, ACTIVE_COURSE) + 0xbe) +
        XTR_RACE_POSE_CARS + XTR_PRIMARY_SPRITES + XTR_TRANSIENT_SPRITES +
        XTR_DUST_CARS * ((XTR_DUST_BANK_BYTES - 2u) / XTR_EFFECT_OBJECT_BYTES);
    xtr_road_reset_colours(r->road_colours);
    r->panorama.source = NULL;
    r->panorama.allocation_attempted = r->panorama.rows != NULL;
    if (capacity <= r->scene_capacity) return true;
    XtrSceneEntry *next = xtr_frame_alloc(capacity * sizeof *next);
    if (!next) return false;
    xtr_frame_free(r->scene);
    r->scene = next;
    r->scene_capacity = capacity;
    return true;
}

static void snapshot_pose(XtrEffectMemory m, uint32_t car)
{
    const XtrDrawPose pose = xtr_draw_pose((XtrViewPose){
        xtr_ram_read16(m, car + 0x8e), xtr_ram_read16(m, car + 0x92), xtr_ram_read16(m, car + 0x8a),
        xtr_ram_read16(m, car + 0x5d), xtr_ram_read16(m, car + 0x57), xtr_ram_read16(m, car + 0x52),
    });
    xtr_ram_write16(m, car + 0x96, pose.x);
    xtr_ram_write16(m, car + 0x98, pose.z);
    xtr_ram_write16(m, car + 0x8c, pose.yaw);
    xtr_ram_write16(m, car + 0x60, pose.body_direction);
    xtr_ram_write16(m, car + 0x62, pose.slip);
    xtr_ram_write16(m, car + 0x54, pose.lean);
}

const char *xtr_render_snapshot(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t count = xtr_ram_read16(m, CAR_COUNT);
    if (!count || count > 8) return "invalid XTR car count for view snapshot";
    xtr_ram_write32(m, VIEW_FIELD, xtr_ram_read32(m, VIEW_FIELD) + 1u);
    const bool tall = xtr_ram_read16(m, VIEW_TALL) != 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t car = ROSTER + CAR_STRIDE * i;
        snapshot_pose(m, car);
        const XtrDrawPosition pos = xtr_draw_position(xtr_ram_read16(m, car + 0x6c), xtr_ram_read16(m, car + 0x70),
                                                      xtr_ram_read16(m, car + 0x78), tall);
        xtr_ram_write16(m, car + 0x74, pos.x);
        xtr_ram_write16(m, car + 0x76, pos.z);
        xtr_ram_write16(m, car + 0x7a, pos.height);
        xtr_ram_write16(m, car + 0x1e, xtr_ram_read16(m, car + 0x1c));
        xtr_ram_write32(m, car + 0x12, xtr_ram_read32(m, car + 4));
    }
    if (xtr_ram_read16(m, EXTRA_ENABLED)) snapshot_pose(m, EXTRA_CAR);
    xtr_ram_write32(m, DRAWN_FIELD, xtr_ram_read32(m, RACE_FIELD));
    finish_callback(f, m);
    return NULL;
}

static const char *draw_backdrop(XtrRaceRenderer *r, XtrEffectMemory m, XtrRenderStats *stats,
                                 Target dest, uint32_t camera,
                                 uint16_t previous)
{
    const uint16_t width = xtr_ram_read16(m, VIEW_WIDTH), height = xtr_ram_read16(m, VIEW_HEIGHT);
    const bool panorama = !(xtr_ram_read16(m, HIDE_PANORAMA) & 0x8000u);
    const bool tall = xtr_ram_read16(m, VIEW_TALL) != 0;
    const XtrBackdropBand band = xtr_backdrop_band(width, height, previous, xtr_ram_read16(m, DIRTY_BOTTOM),
                                                    xtr_ram_read16(m, ROAD_ROWS), panorama, tall);
    if (panorama && !dest.motion) xtr_ram_write16(m, DIRTY_BOTTOM, band.bottom);
    if (!dest.pixels) return NULL;
    if (dest.linear && dest.output_height) {
        /* Ground and panorama cover their own rows. Sprites initialize only
           the sky rows they can touch. */
        if (!panorama) *dest.clear_sky_rows = dest.height - dest.road_rows;
    } else if (dest.linear || band.clear_bytes) {
        memset(dest.pixels + (dest.linear ? 0 : band.clear_offset), XTR_SKY_INDEX,
               dest.linear ? (size_t)dest.pitch * dest.height : band.clear_bytes);
        if (stats) ++stats->clears;
    }
    if (panorama) {
        const bool dense = xtr_ram_read16(m, VIEW_DENSE) != 0;
        const XtrPanorama plot = xtr_panorama_plan(width, xtr_ram_read16(m, SKY_ROWS),
                                                   view_yaw(m, dest, camera), dense, tall);
        const uint32_t address = xtr_ram_read32(m, PANORAMA_PIXELS);
        bool drawn;
        if (dest.output_height) {
            drawn = xtr_panorama_draw_sampled_cached(plot, dest.width, dest.pitch, dest.height, height, dest.road_rows,
                                                     dest.output_height * dest.samples, dest.pixels,
                                                     span(m, address, 360u * 30), dest.clear_sky_rows, &r->panorama);
        } else if (dest.linear) {
            drawn = xtr_panorama_draw_linear(plot, dest.width, dest.pitch, dest.height, dest.pixels, span(m, address, 360u * 30));
        } else {
            const uint64_t source_size = xtr_panorama_source_size(plot);
            if (source_size > UINT32_MAX) return "XTR panorama exceeds its storage range";
            const uint8_t *source = span(m, address, (uint32_t)source_size);
            const uint8_t *steps = span(m, xtr_ram_read32(m, COLUMN_STEPS), 4u * width);
            drawn = xtr_panorama_draw(plot, dest.pixels, (uint32_t)width * height, source, (size_t)source_size, steps);
        }
        if (!drawn)
            return "XTR panorama columns exceed the viewport";
        if (stats) {
            ++stats->panoramas;
            stats->tall_panoramas += tall;
            stats->dense_panoramas += dense;
        }
    }
    return NULL;
}

typedef struct {
    XtrEffectMemory memory;
    uint32_t tiles, last_address;
    const uint8_t *map, *margin, *last_texture;
} TrackTextures;

static const uint8_t *road_texture(void *context, int32_t tile)
{
    const TrackTextures *t = context;
    return span(t->memory, xtr_ram_read32(t->memory, t->tiles + 4u * (uint32_t)tile), 0x4000);
}

static const uint8_t *road_grid_texture(void *context, int32_t x, int32_t z)
{
    TrackTextures *t = context;
    if (x < 0 || x >= XTR_TRACK_TILE_COLUMNS || z < 0 || z >= XTR_TRACK_TILE_ROWS)
        return t->margin;
    /* The loader resolves a contiguous grid of big-endian tile addresses.
       Read live entries, but reuse the checked texture span for runs of
       identical tiles. Track edits remain visible on the next draw. */
    const uint8_t *entry = t->map + 4 * (z * XTR_TRACK_TILE_COLUMNS + x);
    const uint32_t address = xtr_read_be32(entry);
    if (!t->last_texture || address != t->last_address) {
        t->last_texture = span(t->memory, address, 0x4000);
        t->last_address = address;
    }
    return t->last_texture;
}

static uint32_t yaw_index(XtrEffectMemory m, uint16_t yaw)
{
    return m.vectors + 2u * xtr_ram_word_index((uint16_t)(720u - yaw));
}

static bool sampled_road(XtrSampledRoad *road, XtrEffectMemory m, uint16_t source_rows, uint16_t target_rows,
                          XtrDrawDistance distance)
{
    if (!target_rows || target_rows > road->capacity) return false;
    const uint16_t camera_height = xtr_ram_read16(m, VIEW_GROUND_HEIGHT);
    const uint16_t horizon = xtr_ram_read16(m, VIEW_ORIGIN);
    const bool tall = xtr_ram_read16(m, VIEW_TALL) != 0;
    if (road->camera_height == camera_height && road->horizon == horizon && road->tall == tall &&
        road->source_rows == source_rows && road->target_rows == target_rows && road->distance == distance) return true;

    road->camera_height = camera_height;
    road->horizon = horizon;
    road->tall = tall;
    road->source_rows = source_rows;
    road->target_rows = target_rows;
    road->distance = distance;
    road->have_lines = false;
    road->road_rows = (uint16_t)xtr_road_sampled_rows(camera_height, horizon, tall, source_rows, target_rows,
                                                    distance, false);
    road->base_road_rows = distance == XTR_DRAW_ORIGINAL ? road->road_rows :
        (uint16_t)xtr_road_sampled_rows(camera_height, horizon, tall, source_rows, target_rows, distance, true);
    /* The depth and reciprocal depend on display geometry, not the camera's
       position or yaw. Reuse them for every viewport with this geometry. */
    for (unsigned i = 0; i < road->road_rows; ++i)
        road->depths[i] = xtr_road_sample_depth_range(camera_height, horizon, tall, i, source_rows,
                                                      target_rows, distance);
    return true;
}

static bool sampled_road_lines(XtrSampledRoad *road, XtrRoadView pose, Target dest, bool half_step)
{
    if (road->have_lines && road->direction_x == pose.direction_x && road->direction_z == pose.direction_z &&
        road->width == dest.width && road->output_height == dest.output_height && road->samples == dest.samples &&
        road->half_step == half_step) return true;

    road->have_lines = false;
    /* A turn changes the scan directions. Moving without turning just
       translates each line's start in the tile grid. */
    const XtrRoadView origin = {.direction_x = pose.direction_x, .direction_z = pose.direction_z};
    for (unsigned i = 0; i < road->road_rows; ++i)
        if (!xtr_road_project_sampled_line(origin, road->depths[i], dest.width, half_step, dest.samples,
                                           dest.output_height, &road->lines[i])) return false;
    road->direction_x = pose.direction_x;
    road->direction_z = pose.direction_z;
    road->width = dest.width;
    road->output_height = dest.output_height;
    road->samples = (uint16_t)dest.samples;
    road->half_step = half_step;
    road->have_lines = true;
    return true;
}

static const char *draw_ground(XtrRaceRenderer *r, XtrEffectMemory m, XtrRenderStats *stats, Target dest,
                               uint32_t dst, uint32_t camera)
{
    const uint32_t angle = yaw_index(m, view_yaw(m, dest, camera));
    const XtrScenePoint origin = view_origin(m, dest, camera);
    const XtrRoadView pose = xtr_road_view(origin.x, origin.z,
                                           xtr_ram_read16(m, angle), xtr_ram_read16(m, angle + 0x168));
    const uint16_t width = xtr_ram_read16(m, VIEW_WIDTH);
    uint32_t output = dst + (uint32_t)width * xtr_ram_read16(m, VIEW_HEIGHT) - width;
    if (!dest.motion) {
        xtr_ram_write16(m, 0x8e1f3e, pose.tile_x);
        xtr_ram_write16(m, 0x8e1f40, pose.tile_z);
        xtr_ram_write16(m, 0x8e1f54, pose.center_x);
        xtr_ram_write16(m, 0x8e1f56, pose.center_z);
        xtr_ram_write32(m, 0x911000, pose.direction_x);
        xtr_ram_write32(m, 0x911004, pose.direction_z);
        xtr_ram_write16(m, 0x8e1f5e, width);
    }
    const uint32_t stride = xtr_ram_read32(m, 0x8e1f5c);
    if (!dest.pixels) {
        xtr_ram_write32(m, 0x8e1f58, output - stride * xtr_ram_read16(m, ROAD_ROWS));
        return NULL;
    }
    const bool half_step = xtr_ram_read16(m, VIEW_DENSE) != 0;
    const uint8_t *lanes = dest.linear ? NULL : span(m, xtr_ram_read32(m, 0x91089e), (width / 2u) * 4u);
    const unsigned gaps[] = {
        xtr_road_pair_gap(xtr_ram_read32(m, 0x910896)), xtr_road_pair_gap(xtr_ram_read32(m, 0x91089a)),
        xtr_road_pair_gap(xtr_ram_read32(m, 0x91088e)), xtr_road_pair_gap(xtr_ram_read32(m, 0x910892)),
    };
    const uint32_t tiles = xtr_ram_read32(m, ROAD_TILE_TABLE);
    /* XHDR's border tile is already resolved in the padded map. It is
       distinct from the descriptor's replacement tile for pickups. */
    TrackTextures textures = {.memory = m, .tiles = tiles};
    if (dest.linear) {
        textures.map = span(m, tiles, XTR_TRACK_TILE_COUNT * 4u);
        textures.margin = span(m, xtr_ram_read32(m, tiles - 4u), 0x4000);
    }
    if (!dest.linear && width > XTR_CHUNKY_WIDTH) return "XTR classic ground is wider than the original raster";
    bool ready[3] = {false, false, false};
    unsigned row = dest.height;
    if (dest.output_height && (!sampled_road(&r->road, m, xtr_ram_read16(m, VIEW_HEIGHT), dest.height, dest.distance) ||
                               dest.road_rows > r->road.road_rows || !sampled_road_lines(&r->road, pose, dest, half_step)))
        return "XTR ground perspective divisor is zero";
    const uint32_t origin_x = (uint32_t)pose.center_x << 10, origin_z = (uint32_t)pose.center_z << 8;
    for (unsigned sample = 0;; ++sample) {
        XtrRoadLine line;
        bool projected;
        if (dest.output_height) {
            if (sample == dest.road_rows) break;
            line = r->road.lines[sample];
            /* A tile occupies 64 texels. X's coordinate includes the
               four-byte texture stride, unlike Z's 16.16 texel coordinate. */
            const uint32_t x = line.local_x + origin_x, z = line.local_z + origin_z;
            line.local_x = x & 0xffffffu;
            line.local_z = z & 0x3fffffu;
            line.tile_x += pose.tile_x + (int32_t)(x >> 24);
            line.tile_z += pose.tile_z + (int32_t)(z >> 22);
            projected = true;
        } else {
            const uint32_t depth = ROW_DEPTHS + 8u * sample;
            const uint32_t distance = xtr_ram_read32(m, depth);
            if (!xtr_road_has_line(distance)) break;
            projected = xtr_road_project_line(pose, distance, xtr_ram_read32(m, depth + 4), dest.width,
                                             half_step, &line);
        }
        if (!row || !projected)
            return "XTR ground perspective divisor is zero";
        uint8_t *pixels = dest.pixels + (size_t)(--row) * dest.pitch;
        bool drawn;
        if (dest.linear) {
            if (dest.rgb) {
                dest.rgb->colours[XTR_SKY_INDEX] = dest.rgb->gradient[row];
                drawn = xtr_road_draw_rgb(line, dest.width, dest.rgb->pixels + row * dest.rgb->pitch,
                                         road_grid_texture, &textures, r->road_colours, dest.rgb->colours);
            } else drawn = xtr_road_draw_linear(line, dest.width, pixels, road_grid_texture, &textures);
        } else {
            const unsigned quadrant = ((line.step_z << 2) & 0x8000u ? 2u : 0u) | (line.step_x >> 31);
            const unsigned gap = gaps[quadrant];
            if (!gap) return "Unknown XTR ground byte layout";
            const unsigned layout = gap == 2 ? 0 : gap == 4 ? 1 : 2;
            uint16_t *order = r->ground_columns + layout * XTR_CHUNKY_WIDTH;
            if (!ready[layout]) {
                if (!xtr_road_column_order(width, gap, lanes, order)) return "XTR ground columns exceed the viewport";
                ready[layout] = true;
            }
            drawn = xtr_road_draw_line(line, width, order, span(m, output, width), road_texture, &textures);
        }
        if (!drawn)
            return "XTR ground sampling failed";
        if (!dest.output_height) output -= stride;
        if (stats) ++stats->ground_rows;
    }
    if (!dest.motion) {
        if (dest.output_height) output -= stride * xtr_ram_read16(m, ROAD_ROWS);
        xtr_ram_write32(m, 0x8e1f58, output);
    }
    return NULL;
}

typedef struct {
    XtrRaceRenderer *renderer;
    XtrEffectMemory memory;
    XtrScenePoint camera;
    XtrSceneBasis basis;
    size_t count;
    XtrDrawDistance distance;
    bool read_only, activation_only;
} Scene;

static bool project(Scene *s, uint32_t object, XtrScenePoint position, bool car)
{
    XtrSceneEntry entry = {.object = object};
    if (!xtr_scene_project_range(s->camera, s->basis, position, car, s->distance, &entry.projection))
        return true;
    XtrRaceRenderer *r = s->renderer;
    if (s->count == r->scene_capacity) return false;
    r->scene[s->count++] = entry;
    return true;
}

static void write_marker(XtrEffectMemory m, uint32_t target, uint16_t direction, XtrScenePoint car)
{
    const uint32_t angle = m.vectors + 2u * xtr_ram_word_index(direction);
    const XtrScenePoint marker = xtr_scene_marker(car, (XtrSceneBasis){
        xtr_ram_read16(m, angle + 0x2d0), xtr_ram_read16(m, angle + 0x168),
    });
    xtr_ram_write16(m, target, marker.x);
    xtr_ram_write16(m, target + 2, marker.z);
}

static bool walk_objects(Scene *s, uint32_t view, uint32_t object, uint16_t last)
{
    const XtrEffectMemory m = s->memory;
    if (last & 0x8000u) return true;
    for (;;) {
        const uint16_t x = xtr_ram_read16(m, object + 2);
        const bool inactive = !s->read_only && (x & 0x8000u);
        const uint32_t owner = inactive && x == 0xfffeu ? xtr_ram_read32(m, MARKER_OWNER) : 0;
        const uint32_t field = inactive ? xtr_ram_read32(m, DRAWN_FIELD) : 0;
        const uint32_t due = inactive ? xtr_ram_read32(m, object + 0xc) : 0;
        const XtrSceneSlot action = xtr_scene_slot(x, inactive && x == 0xfffeu &&
                                                   owner == xtr_ram_read32(m, view + 0x16), field, due);
        switch (action) {
        case XTR_SCENE_END: return true;
        case XTR_SCENE_GAP: object += 16; continue;
        case XTR_SCENE_PLACE_MARKER: {
            const uint32_t marker = xtr_ram_read16(m, object + 8) ? MARKER_SECOND : MARKER_FIRST;
            const uint32_t pos = xtr_ram_read32(m, marker);
            xtr_ram_write32(m, object + 2, pos);
            if (!pos) {
                xtr_ram_write16(m, owner, (uint16_t)(xtr_ram_read16(m, owner) - 1u));
                break;
            }
            xtr_ram_write32(m, object + 0xc, xtr_ram_read32(m, RACE_FIELD));
            xtr_ram_write16(m, object + 8, xtr_ram_read16(m, object + 6));
            xtr_ram_write16(m, object + 6, 1);
            xtr_ram_write32(m, marker, 0);
            continue;
        }
        case XTR_SCENE_WAKE_OBJECT:
            if (s->read_only) break;
            xtr_ram_write32(m, object + 0xc, field);
            xtr_ram_write16(m, object + 2, xtr_ram_read16(m, object + 8));
            xtr_ram_write16(m, object + 8, xtr_ram_read16(m, object + 6));
            xtr_ram_write16(m, object + 6, 1);
            continue;
        case XTR_SCENE_PROJECT:
            if (!s->activation_only && !project(s, object, (XtrScenePoint){x, xtr_ram_read16(m, object + 4)}, false))
                return false;
            break;
        case XTR_SCENE_KEEP: break;
        }
        object += 16;
        if (!last--) return true;
    }
}

static bool walk_owned(Scene *s, uint32_t view, uint32_t list)
{
    if (!s->read_only) xtr_ram_write32(s->memory, MARKER_OWNER, list);
    return walk_objects(s, view, list + 2, xtr_ram_read16(s->memory, list));
}

typedef struct {
    XtrEffectMemory memory;
    const XtrRaceMotion *motion;
} ArtMemory;

static uint8_t art_byte(void *context, uint32_t at)
{
    return xtr_ram_read8(((const ArtMemory *)context)->memory, at);
}
static uint16_t art_word(void *context, uint32_t at)
{
    const ArtMemory *art = context;
    if (art->motion && at >= ROSTER && at < EXTRA_CAR + CAR_STRIDE) {
        const uint32_t offset = (at - ROSTER) % CAR_STRIDE;
        const XtrRaceMotionPose *pose = motion_pose(art->motion, at - offset);
        if (pose) {
            if (offset == 0x8c) return pose->yaw;
            if (offset == 0x60) return pose->bearing;
            if (offset == 0x7a) return pose->height;
        }
    }
    return xtr_ram_read16(art->memory, at);
}
static uint32_t art_long(void *context, uint32_t at)
{
    return xtr_ram_read32(((const ArtMemory *)context)->memory, at);
}

static const char *draw_scene(const Scene *s, XtrRenderStats *stats, Target dest, uint32_t camera)
{
    XtrEffectMemory m = s->memory;
    XtrSpriteView view = {
        dest.width, dest.height, xtr_ram_read16(m, VIEW_GROUND_HEIGHT),
        xtr_ram_read16(m, VIEW_ORIGIN), xtr_ram_read16(m, DIRTY_BOTTOM),
        xtr_ram_read16(m, VIEW_TALL) != 0, xtr_ram_read16(m, VIEW_DENSE) != 0,
        dest.output_height ? xtr_ram_read16(m, VIEW_HEIGHT) : 0,
        dest.output_height * dest.samples,
    };
    ArtMemory art = {m, dest.motion};
    const XtrSpriteArtReader reader = {&art, art_byte, art_word, art_long};
    const XtrSpriteArtBanks banks = {
        0x8e5e7c, 0x8e157a, xtr_ram_read32(m, 0x8e1546), 0x90ceda,
        m.decay_sprite_bank, camera, camera == EXTRA_CAR, (xtr_ram_read8(m, 0x8e14c1) & 1u) != 0,
        xtr_ram_read32(m, ACTIVE_COURSE),
    };
    const uint32_t table = xtr_ram_read32(m, COLUMN_STEPS);
    const uint16_t previous = view.dirty_bottom;
    for (size_t i = 0; i < s->count; ++i) {
        const XtrSpriteArt sprite = xtr_race_sprite_art(reader, banks, s->renderer->scene[i]);
        if (sprite.status == XTR_ART_INVALID_FRAME) return "XTR race object frame is outside the original frame range";
        if (sprite.status == XTR_ART_SKIP) continue;
        XtrSpritePlacement position = dest.linear ? xtr_project_wide_sprite(view, sprite.pose) :
                                                    xtr_project_sprite(view, sprite.pose);
        if (position.visibility == XTR_SPRITE_INVALID_PROJECTION) return "XTR projected sprite divisor is zero";
        view.dirty_bottom = position.dirty_bottom;
        if (!dest.pixels || position.visibility != XTR_SPRITE_VISIBLE) continue;

        const uint16_t x = position.x;
        XtrSpriteBlit draw = position.blit;
        const uint32_t column = dest.linear ? x : xtr_ram_word_index((uint16_t)(x & 0xffe0u)) +
                                                 xtr_ram_read32(m, table - 128u + (x & 31u) * 4u);
        draw.stride = dest.pitch;
        draw.before_first_pixel = (uint32_t)(view.height - position.y) * dest.pitch + column;
        const uint32_t target_size = (uint32_t)dest.pitch * view.height;
        const uint8_t *texture = span(m, sprite.pixels, (uint32_t)draw.source_width * draw.source_height);
        const uint8_t *columns = dest.linear ? NULL : span(m, table + (uint32_t)x * 4u, draw.columns * 4u);
        if (dest.output_height && !dest.rgb) {
            const int top = view.height - position.y - draw.rows;
            if (top >= 0 && top < *dest.clear_sky_rows) {
                memset(dest.pixels + (size_t)top * dest.pitch, XTR_SKY_INDEX,
                       (size_t)(*dest.clear_sky_rows - top) * dest.pitch);
                *dest.clear_sky_rows = (uint16_t)top;
            }
        }
        const XtrSpriteResult result = dest.rgb ?
            xtr_draw_sprite_rgb(draw, dest.rgb->pixels, dest.rgb->pitch, dest.width, dest.height,
                                texture, dest.rgb->colours, dest.rgb->gradient) :
            xtr_draw_sprite(draw, dest.pixels, target_size, texture, columns);
        if (result != XTR_SPRITE_OK) {
            if (stats) {
                const uint32_t object = s->renderer->scene[i].object;
                fprintf(stderr, "Sprite object $%08x words %04x %04x %04x %04x data %08x %08x pixels $%08x\n",
                        object, xtr_ram_read16(m, object), xtr_ram_read16(m, object + 2),
                        xtr_ram_read16(m, object + 4), xtr_ram_read16(m, object + 6),
                        xtr_ram_read32(m, object + 8), xtr_ram_read32(m, object + 12), sprite.pixels);
                fprintf(stderr, "Sprite %u room %ux%u source %ux%u draw %ux%u dest %x x %x+%x y %x+%x carry %d mirror %d\n",
                        (unsigned)result, (unsigned)view.width, (unsigned)view.height,
                        (unsigned)draw.source_width, (unsigned)draw.source_height, (unsigned)draw.columns,
                        (unsigned)draw.rows, draw.before_first_pixel, draw.column_phase, draw.column_step,
                        draw.row_phase, draw.row_step, draw.row_carry, draw.mirror);
            }
            return "XTR projected sprite exceeds its draw bounds";
        }
        if (dest.rgb && dest.rgb->retained_sky) {
            const unsigned bottom = view.height - position.y;
            const unsigned top = bottom - draw.rows;
            const unsigned past = bottom < dest.rgb->solid_sky_rows ? bottom : dest.rgb->solid_sky_rows;
            if (top < past)
                memset(dest.rgb->retained_sky + top, 0, (past - top) * sizeof *dest.rgb->retained_sky);
        }
        if (stats) {
            ++stats->sprites;
            stats->mirrored_sprites += draw.mirror;
        }
    }
    if (!dest.motion && previous != view.dirty_bottom) xtr_ram_write16(m, DIRTY_BOTTOM, view.dirty_bottom);
    return NULL;
}

static const char *render_scene(XtrRaceRenderer *r, XtrEffectMemory m, XtrRenderStats *stats, Target dest,
                                uint32_t view)
{
    const char *full = "XTR scene draw list exceeds the course reservation";
    if (!dest.motion) {
        const XtrScenePoint origin = {xtr_ram_read16(m, view + 0x74), xtr_ram_read16(m, view + 0x76)};
        const XtrSceneMarkerAngles angles = xtr_scene_marker_angles(xtr_ram_read16(m, view + 0x60));
        write_marker(m, MARKER_SECOND, angles.second, origin);
        write_marker(m, MARKER_FIRST, angles.first, origin);
    }

    /* A sampled view draws the full canvas when it presents. Its field pass
       still places markers and wakes objects before the next simulation step. */
    const bool activation_only = dest.output_height && !dest.pixels;
    Scene scene = {
        .renderer = r, .memory = m, .distance = dest.distance,
        .read_only = dest.motion != NULL, .activation_only = activation_only,
    };
    size_t cars = 0, cars_and_effects = 0;
    const uint16_t count = xtr_ram_read16(m, CAR_COUNT);
    if (!count || count > 8) return "invalid XTR car count for scene";
    if (!activation_only) {
        const uint32_t angle = yaw_index(m, view_yaw(m, dest, view));
        scene.camera = view_origin(m, dest, view);
        scene.basis = (XtrSceneBasis){xtr_ram_read16(m, angle), xtr_ram_read16(m, angle + 0x168)};
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t car = ROSTER + CAR_STRIDE * i;
            const XtrRaceMotionPose *pose = motion_pose(dest.motion, car);
            const XtrScenePoint point = pose ? (XtrScenePoint){pose->car_x >> 17, pose->car_z >> 17} :
                                              (XtrScenePoint){xtr_ram_read16(m, car + 0x74), xtr_ram_read16(m, car + 0x76)};
            if (!project(&scene, car, point, true))
                return full;
        }
        cars = scene.count;
        uint16_t last = xtr_ram_read16(m, EFFECT_LAST);
        if (!(last & 0x8000u)) {
            uint32_t effect = xtr_ram_read32(m, EFFECT_LIST);
            do {
                uint16_t x;
                while (!(x = xtr_ram_read16(m, effect + 2)) || (x & 0x8000u)) effect += 16;
                const uint32_t graphic = xtr_ram_read32(m, effect + 8);
                const XtrScenePoint pos = xtr_scene_effect_position((XtrScenePoint){x, xtr_ram_read16(m, effect + 4)},
                    (XtrScenePoint){xtr_ram_read16(m, graphic), xtr_ram_read16(m, graphic + 8)});
                if (!project(&scene, effect, pos, false)) return full;
                effect += 16;
            } while (last--);
        }
        cars_and_effects = scene.count;
    }
    if (!walk_objects(&scene, view, xtr_ram_read32(m, TRANSIENT_OBJECTS), xtr_ram_read16(m, TRANSIENT_LAST)) ||
        !walk_objects(&scene, view, xtr_ram_read32(m, PRIMARY_OBJECTS), xtr_ram_read16(m, PRIMARY_LAST)))
        return full;
    const uint16_t owned = xtr_ram_read16(m, OWNED_MODE);
    if (!(owned & 0x8000u)) {
        if (!owned) {
            if (!walk_owned(&scene, view, xtr_ram_read32(m, view + 0x16))) return full;
        } else {
            for (uint32_t i = 1; i <= 8; ++i)
                if (!walk_owned(&scene, view, xtr_ram_read32(m, OWNED_LISTS - 4u * i))) return full;
        }
    }
    if (stats) {
        stats->cars += (unsigned)cars;
        stats->effects += (unsigned)(cars_and_effects - cars);
        stats->objects += (unsigned)(scene.count - cars_and_effects);
    }
    if (activation_only) return NULL;
    if (dest.pixels) xtr_scene_sort(r->scene, scene.count);
    return draw_scene(&scene, stats, dest, view);
}

static const char *draw_view(XtrRaceRenderer *r, XtrEffectMemory m, XtrRenderStats *stats, Target surface,
                             uint32_t dst, uint32_t camera, uint16_t previous)
{
    const char *error = draw_backdrop(r, m, stats, surface, camera, previous);
    if (!error && surface.rgb)
        xtr_race_present_rgb_sky(surface.rgb, surface.pixels, surface.pitch, surface.height - surface.road_rows,
                                 *surface.clear_sky_rows);
    if (!error) error = draw_ground(r, m, stats, surface, dst, camera);
    if (!error) error = render_scene(r, m, stats, surface, camera);
    return error;
}

const char *xtr_render_viewports(XtrRaceRenderer *r, XtrCallbackState *f, XtrEffectMemory m, bool trace)
{
    XtrRenderStats *stats = trace ? &r->stats : NULL;
    const uint32_t bank = xtr_ram_read32(m, DRAWING_BANK);
    uint32_t dst = bank;
    const uint16_t width = xtr_ram_read16(m, VIEW_WIDTH), height = xtr_ram_read16(m, VIEW_HEIGHT);
    const unsigned count = xtr_ram_read16(m, LOCAL_VIEWS) + (xtr_ram_read16(m, EXTRA_ENABLED) != 0);
    const uint16_t output_height = r->output_height;
    const bool wide = r->output_width > XTR_CHUNKY_WIDTH || output_height;
    const XtrDrawDistance distance = output_height ? r->distance : XTR_DRAW_ORIGINAL;
    const XtrRaceCanvas previous_canvas = r->canvas;
    r->canvas_profile = wide ? xtr_ram_read32(m, ACTIVE_PROFILE) : 0;
    /* With width expansion, the native draw owners write a linear canvas
       instead of the old lane buffer. Restore all old banks on return. */
    if (!wide && r->canvas.pixels) xtr_display_reset_dirty_rows(m, (uint16_t)(height - 1u));
    r->canvas = (XtrRaceCanvas){0};
    uint16_t columns = width, rows = height, road_rows = 0, base_road_rows = 0;
    const unsigned samples = count > 1 && width <= XTR_CHUNKY_WIDTH / 2 ? 2u : 1u;
    if (wide) {
        columns = output_height ? r->output_width : (uint16_t)(r->output_width / samples);
        if (!count || count > 4 || !width || !height || height > XTR_CHUNKY_HEIGHT ||
            columns < width || (!output_height && (columns & 1u)) || r->output_width > XTR_RACE_MAX_COLUMNS ||
            (output_height && output_height < XTR_CHUNKY_HEIGHT) || output_height > XTR_RACE_MAX_ROWS ||
            (uint32_t)output_height * columns > XTR_RACE_MAX_PIXELS)
            return "Unsupported XTR wide race canvas";
        if (output_height) {
            const bool tall = xtr_ram_read16(m, VIEW_TALL) != 0;
            const unsigned reference_rows = count == 1 ? height : xtr_race_panel_rows(height, count, tall);
            rows = (uint16_t)(reference_rows * output_height / XTR_CHUNKY_HEIGHT);
            if (!sampled_road(&r->road, m, height, rows, distance)) return "XTR road projection exceeds its reservation";
            road_rows = r->road.road_rows;
            base_road_rows = r->road.base_road_rows;
        }
        const uint16_t pitch = (uint16_t)xtr_cache_pitch(columns);
        const size_t bytes = (size_t)pitch * rows * count;
        if (bytes > r->wide_capacity) return "XTR wide race canvas exceeds its reservation";
        r->canvas = (XtrRaceCanvas){r->wide_pixels, columns, rows, (uint16_t)count, r->output_width,
                                   output_height, road_rows, base_road_rows, pitch};
    }
    const uint16_t pitch = wide ? r->canvas.pitch : columns;
    const uint32_t view_bytes = (uint32_t)pitch * rows;
    /* A sampled frame redraws the full visible area at presentation time.
       Keep scene activation and the buffer ring current on intervening fields.
       Paint the first frame and any changed layout or paused frame. */
    const bool metadata_only = r->smooth && output_height && r->have_motion && !trace &&
        previous_canvas.pixels && previous_canvas.columns == columns && previous_canvas.rows == rows &&
        previous_canvas.count == count && previous_canvas.output_height == output_height &&
        r->current.profile == r->canvas_profile && xtr_ram_read16(m, PAUSE_STATE) != 1;
    if (metadata_only)
        memcpy(r->canvas.clear_sky_rows, previous_canvas.clear_sky_rows, sizeof r->canvas.clear_sky_rows);
    unsigned index = 0;
    const uint16_t first = xtr_ram_read16(m, LINK_ORDER) ? xtr_ram_read16(m, LINK_FIRST_COUNT) : 0;
    XtrViewportCursor views = xtr_first_viewport(xtr_ram_read16(m, LOCAL_VIEWS), first,
                                                  xtr_ram_read16(m, EXTRA_ENABLED) != 0);
    xtr_ram_write32(m, VIEW_CURSOR, dst);
    xtr_ram_write16(m, LAST_VIEW, views.last_slot);
    xtr_ram_write32(m, ACTIVE_CAMERA, ROSTER + views.camera_offset);
    for (;;) {
        xtr_ram_write16(m, ACTIVE_VIEW, views.slot);
        const uint32_t camera = ROSTER + views.camera_offset;
        const uint32_t band = bank + 4u * xtr_ram_word_index(views.slot);
        const uint16_t previous = xtr_ram_read16(m, band + 2);
        xtr_ram_write16(m, band, previous);
        xtr_ram_write16(m, DIRTY_BOTTOM, (uint16_t)(xtr_ram_read16(m, ROAD_ROWS) - 1u));
        uint8_t *pixels = metadata_only ? NULL : wide ? r->wide_pixels + index * view_bytes : span(m, dst, view_bytes);
        const Target surface = {pixels,
                                columns, rows, wide, output_height, road_rows, samples, distance, NULL, pitch,
                                output_height ? &r->canvas.clear_sky_rows[index] : NULL};
        const char *error = draw_view(r, m, stats, surface, dst, camera, previous);
        if (error) return error;
        const uint16_t bottom = xtr_ram_read16(m, DIRTY_BOTTOM);
        xtr_ram_write16(m, band + 2, bottom);
        xtr_ram_write16(m, band, xtr_viewport_dirty_extent(previous, bottom));
        dst += xtr_ram_read32(m, VIEW_STRIDE);
        ++index;
        xtr_ram_write32(m, VIEW_CURSOR, dst);
        const bool next = xtr_next_viewport(&views);
        xtr_ram_write32(m, ACTIVE_CAMERA, ROSTER + views.camera_offset);
        if (!next) break;
    }
    if (!metadata_only) r->indexed_stale = false;
    finish_callback(f, m);
    return NULL;
}

static XtrRaceMotionPose sample_pose(XtrEffectMemory m, uint32_t car, bool tall)
{
    return (XtrRaceMotionPose){
        xtr_ram_read32(m, car + 0x8e), xtr_ram_read32(m, car + 0x92),
        xtr_ram_read32(m, car + 0x6c), xtr_ram_read32(m, car + 0x70),
        xtr_ram_read16(m, car + 0x8a), (uint16_t)(xtr_ram_read16(m, car + 0x5d) >> 2),
        xtr_draw_position(0, 0, xtr_ram_read16(m, car + 0x78), tall).height,
    };
}

void xtr_render_sample_motion(XtrRaceRenderer *r, XtrEffectMemory m)
{
    XtrRaceMotion next = {
        .course = xtr_ram_read32(m, ACTIVE_COURSE),
        .cars = xtr_ram_read16(m, CAR_COUNT), .views = xtr_ram_read16(m, LOCAL_VIEWS),
        .profile = xtr_ram_read32(m, ACTIVE_PROFILE),
        .extra = xtr_ram_read16(m, EXTRA_ENABLED) != 0,
    };
    if (!next.cars || next.cars > XTR_RACE_POSE_CARS) {
        r->have_motion = false;
        return;
    }
    const bool tall = xtr_ram_read16(m, VIEW_TALL) != 0;
    for (unsigned i = 0; i < next.cars; ++i) next.pose[i] = sample_pose(m, ROSTER + CAR_STRIDE * i, tall);
    if (next.extra) {
        next.pose[XTR_RACE_POSE_EXTRA] = sample_pose(m, EXTRA_CAR, tall);
        next.extra_target = xtr_ram_read32(m, EXTRA_CAR + 0x82);
        next.extra_yaw_mode = xtr_ram_read16(m, XTR_EXTRA_VIEW_CONFIG + 6);
    }
    const XtrRaceMotion *now = &r->current;
    const bool consecutive = r->have_motion && now->course == next.course && now->cars == next.cars &&
                             now->views == next.views && now->profile == next.profile && now->extra == next.extra;
    r->previous = consecutive ? *now : next;
    r->current = next;
    r->have_motion = true;
}

static int64_t signed_delta(uint32_t before, uint32_t after)
{
    const uint32_t delta = after - before;
    return delta & UINT32_C(0x80000000) ? (int64_t)delta - INT64_C(0x100000000) : delta;
}

static bool continuous(uint32_t x0, uint32_t z0, uint32_t x1, uint32_t z1)
{
    /* A one-field jump of a whole track tile is a cut, not a camera pan.
       The positions have 16 fraction bits and two units per map texel. */
    const int64_t tile = INT64_C(128) << 17;
    const int64_t dx = signed_delta(x0, x1), dz = signed_delta(z0, z1);
    return dx > -tile && dx < tile && dz > -tile && dz < tile;
}

static uint32_t blend_position(uint32_t a, uint32_t b, unsigned fraction)
{
    return a + (uint32_t)(signed_delta(a, b) * fraction / XTR_RACE_BLEND_ONE);
}

static uint16_t blend_angle(uint16_t a, uint16_t b, unsigned fraction)
{
    if (a >= 720 || b >= 720) return b;
    int delta = (int)b - a;
    if (delta > 360) delta -= 720;
    if (delta < -360) delta += 720;
    const int part = (delta * (int)fraction + (delta < 0 ? -32768 : 32768)) / XTR_RACE_BLEND_ONE;
    return (uint16_t)((a + part + 720) % 720);
}

static XtrRaceMotion blend_motion(const XtrRaceRenderer *r, unsigned fraction)
{
    XtrRaceMotion at = r->current;
    if (fraction >= XTR_RACE_BLEND_ONE) return at;
    const XtrRaceMotion *prev = &r->previous;
    for (unsigned i = 0; i <= XTR_RACE_POSE_EXTRA; ++i) {
        XtrRaceMotionPose *b = &at.pose[i];
        const XtrRaceMotionPose *a = &prev->pose[i];
        if (i == XTR_RACE_POSE_EXTRA) {
            if (!at.extra || prev->extra_target != at.extra_target || prev->extra_yaw_mode != at.extra_yaw_mode)
                continue;
        } else if (i >= at.cars) continue;
        if (continuous(a->camera_x, a->camera_z, b->camera_x, b->camera_z)) {
            b->camera_x = blend_position(a->camera_x, b->camera_x, fraction);
            b->camera_z = blend_position(a->camera_z, b->camera_z, fraction);
            b->yaw = blend_angle(a->yaw, b->yaw, fraction);
        }
        if (i != XTR_RACE_POSE_EXTRA && continuous(a->car_x, a->car_z, b->car_x, b->car_z)) {
            b->car_x = blend_position(a->car_x, b->car_x, fraction);
            b->car_z = blend_position(a->car_z, b->car_z, fraction);
            b->bearing = blend_angle(a->bearing, b->bearing, fraction);
            b->height = (uint16_t)(blend_position((uint32_t)a->height << 16, (uint32_t)b->height << 16,
                                                 fraction) >> 16);
        }
    }
    return at;
}

bool xtr_render_can_draw_rgb(const XtrRaceRenderer *r)
{
    const XtrRaceCanvas *canvas = &r->canvas;
    return r->have_motion && canvas->pixels && canvas->output_height && canvas->count == 1 &&
           canvas->rows == canvas->output_height && canvas->columns == canvas->output_width &&
           r->canvas_profile == r->current.profile && r->current.views == 1 && !r->current.extra;
}

static const char *render_motion(XtrRaceRenderer *r, XtrEffectMemory m, unsigned fraction,
                                 XtrRaceRgb *rgb, uint8_t *scratch)
{
    const XtrRaceCanvas canvas = r->canvas;
    if ((!r->have_motion && !r->indexed_stale) || !canvas.pixels || !canvas.output_height) return NULL;
    /* A pause can hold the last published camera while no new motion is sampled.
       Rebuild its indexed surface on demand after a direct present. */
    const XtrRaceMotion at = r->have_motion ? blend_motion(r, fraction) : r->current;
    if (canvas.count != at.views + at.extra || r->canvas_profile != at.profile)
        return NULL; /* Mode change awaiting publication. */
    const uint16_t first = xtr_ram_read16(m, LINK_ORDER) ? xtr_ram_read16(m, LINK_FIRST_COUNT) : 0;
    XtrViewportCursor views = xtr_first_viewport(at.views, first, at.extra);
    const unsigned samples = canvas.count > 1 && xtr_ram_read16(m, VIEW_WIDTH) <= XTR_CHUNKY_WIDTH / 2 ? 2u : 1u;
    const uint16_t pitch = canvas.pitch;
    const size_t bytes = (size_t)pitch * canvas.rows;
    for (unsigned i = 0; i < canvas.count; ++i) {
        uint16_t clear_sky = 0;
        const Target dest = {
            rgb ? scratch : r->wide_pixels + i * bytes, canvas.columns, canvas.rows, true, canvas.output_height,
            canvas.road_rows, samples, r->distance, &at, pitch, rgb ? &clear_sky : &r->canvas.clear_sky_rows[i], rgb,
        };
        const char *error = draw_view(r, m, NULL, dest, 0, ROSTER + views.camera_offset, 0);
        if (error) return error;
        if (!xtr_next_viewport(&views)) break;
    }
    r->indexed_stale = rgb != NULL;
    return NULL;
}

const char *xtr_render_present(XtrRaceRenderer *r, XtrEffectMemory m, unsigned fraction)
{
    return render_motion(r, m, fraction, NULL, NULL);
}

const char *xtr_render_present_rgb(XtrRaceRenderer *r, XtrEffectMemory m, XtrRaceRgb *rgb, uint8_t *scratch)
{
    return render_motion(r, m, XTR_RACE_BLEND_ONE, rgb, scratch);
}
