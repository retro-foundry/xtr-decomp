#include "race_projection.h"
#include "track_chunks.h"

enum { ORIGINAL_ROAD_CUTOFF = 0x37000 };

static int32_t signed_word(uint16_t word)
{
    return word & 0x8000u ? (int32_t)word - 65536 : word;
}

static int64_t signed_long(uint32_t value)
{
    return value & UINT32_C(0x80000000) ? (int64_t)value - INT64_C(0x100000000) : value;
}

static uint32_t asr_long(uint32_t value, unsigned bits)
{
    const uint32_t sign_bits = UINT32_C(0) - (value >> 31);
    return (value >> bits) | (sign_bits << (32 - bits));
}

static uint16_t asr_word(uint16_t value, unsigned bits)
{
    return (uint16_t)asr_long((uint32_t)signed_word(value), bits);
}

static uint32_t perspective_step(uint32_t direction, int64_t scale, bool half_step)
{
    const uint32_t numerator = direction << 14;
    const int32_t signed_numerator = (int32_t)signed_long(numerator);
    uint32_t step;
    if (scale > INT32_MAX) {
        step = scale == INT64_C(0x80000000) && signed_numerator == INT32_MIN ? UINT32_MAX : 0;
    } else if (signed_numerator == INT32_MIN && scale == -1) {
        step = numerator;
    } else {
        step = (uint32_t)(signed_numerator / (int32_t)scale);
    }
    return half_step ? asr_long(step, 1) : step;
}

XtrRoadView xtr_road_view(uint16_t x, uint16_t z, uint16_t basis_x, uint16_t basis_z)
{
    return (XtrRoadView){
        .tile_x = x >> 6, .tile_z = z >> 6,
        .center_x = (uint16_t)(((x & 63u) << 8) + 128),
        .center_z = (uint16_t)(((z & 63u) << 8) + 128),
        .direction_x = (uint32_t)signed_word(asr_word(basis_x, 6)),
        .direction_z = (uint32_t)signed_word(asr_word(basis_z, 6)),
    };
}

bool xtr_road_has_line(uint32_t distance)
{
    return signed_long(distance) < ORIGINAL_ROAD_CUTOFF;
}

bool xtr_rebuild_road_projection(uint16_t camera_height, uint16_t horizon, bool tall,
                                 uint16_t width, uint16_t height, XtrProjectionRow *table,
                                 XtrHorizonProjection *projection)
{
    if (horizon < 2 || horizon > XTR_PROJECTION_MAX_HORIZON || horizon > height || !width)
        return false;
    /* $918ba0, both display-height branches. The first distance >= the
     * floor cutoff is counted in the pixel offset, but is not a road row. */
    const uint32_t numerator = (uint32_t)camera_height << (tall ? 15 : 14);
    uint16_t road_rows = (uint16_t)(horizon - 1);
    for (uint16_t row = 0; row < horizon - 1; ++row) {
        const uint32_t distance = numerator / (horizon - row) + 0x200;
        table[row] = (XtrProjectionRow){distance, UINT32_C(0x10000000) / distance};
        if (road_rows == horizon - 1 && !xtr_road_has_line(distance))
            road_rows = row;
    }
    *projection = (XtrHorizonProjection){
        .road_rows = road_rows, .sky_rows = (uint16_t)(height - 1 - road_rows),
        .last_row = (uint16_t)(height - 1), .cutoff_offset = (uint32_t)(road_rows + 1u) * width,
    };
    return true;
}

bool xtr_road_project_line(XtrRoadView view, uint32_t distance, uint32_t scale,
                           uint16_t width, bool half_step, XtrRoadLine *line)
{
    if (!scale)
        return false;
    const uint32_t step_x = perspective_step(view.direction_x, signed_long(scale), half_step);
    const uint32_t step_z = perspective_step(view.direction_z, signed_long(scale), half_step);
    const int32_t half_width = width >> 1;
    const uint32_t left_x = view.center_x - asr_long(view.direction_x * distance, 8) -
                            (uint32_t)(signed_word((uint16_t)step_z) * half_width);
    const uint32_t left_z = view.center_z - asr_long(view.direction_z * distance, 8) +
                            (uint32_t)(signed_word((uint16_t)step_x) * half_width);
    const uint32_t pixel_x = asr_long(left_x, 8), pixel_z = asr_long(left_z, 8);
    const uint16_t tile_x = (uint16_t)(view.tile_x + asr_word((uint16_t)pixel_x, 6));
    const uint16_t tile_z = (uint16_t)(view.tile_z + asr_word((uint16_t)pixel_z, 6));
    const uint16_t tile_slot = (uint16_t)(((uint32_t)tile_z << 7) + tile_x);
    *line = (XtrRoadLine){
        .step_x = step_x, .step_z = step_z,
        .local_x = (left_x & 0x3fffu) << 2, .local_z = left_z & 0x3fffu,
        .tile_slot = tile_slot,
        /* The lane raster addresses a word-sized map slot. A very wide
           native scan can start beyond that window, so keep its signed
           two-dimensional coordinates before the original word wrap. */
        .tile_x = (int32_t)(view.tile_x + signed_long(asr_long(left_x, 14))),
        .tile_z = (int32_t)(view.tile_z + signed_long(asr_long(left_z, 14))),
    };
    return true;
}

XtrProjectionRow xtr_road_sample_depth_range(uint16_t camera_height, uint16_t horizon, bool tall,
                                             unsigned row, unsigned source_rows, unsigned target_rows, XtrDrawDistance range)
{
    if (horizon < 2 || !source_rows || !target_rows || row >= target_rows) return (XtrProjectionRow){0};
    const uint32_t y = row * source_rows;
    /* Only the full course view can sample inside the last native row
       before the horizon. Never reach the perspective singularity. */
    if (y >= (horizon - (range != XTR_DRAW_FULL)) * target_rows) return (XtrProjectionRow){0};
    /* Same perspective as $918ba0, now at fractional original scanlines. */
    const uint64_t height = (uint64_t)camera_height << (tall ? 15 : 14);
    const uint64_t numerator = height * target_rows;
    const unsigned denominator = horizon * target_rows - y;
    const uint64_t quotient = numerator <= UINT32_MAX ? (uint32_t)numerator / denominator : numerator / denominator;
    const uint64_t distance = quotient + 0x200u;
    const unsigned cutoff = range == XTR_DRAW_FULL ? XTR_TRACK_FAR_DEPTH * 256u :
        ORIGINAL_ROAD_CUTOFF * (range == XTR_DRAW_EXTENDED ? XTR_EXTENDED_DRAW_MULTIPLIER : 1u);
    if (distance >= cutoff) return (XtrProjectionRow){0};
    const uint32_t sample = (uint32_t)distance;
    return (XtrProjectionRow){sample, UINT32_C(0x10000000) / sample};
}

unsigned xtr_road_sampled_rows(uint16_t camera_height, uint16_t horizon, bool tall, unsigned source_rows,
                               unsigned target_rows, XtrDrawDistance range, bool original_cutoff)
{
    /* The sampled distance increases with row until the cutoff. Count
       the visible rows without projecting every one during game ticks. */
    unsigned first = 0, end = target_rows;
    while (first < end) {
        const unsigned row = first + (end - first) / 2;
        const XtrProjectionRow depth = xtr_road_sample_depth_range(camera_height, horizon, tall,
                                                                   row, source_rows, target_rows, range);
        if (depth.distance && (!original_cutoff || xtr_road_has_line(depth.distance))) first = row + 1;
        else end = row;
    }
    return first;
}

XtrProjectionRow xtr_road_sample_depth(uint16_t camera_height, uint16_t horizon, bool tall,
                                       unsigned row, unsigned source_rows, unsigned target_rows)
{
    return xtr_road_sample_depth_range(camera_height, horizon, tall, row, source_rows, target_rows, XTR_DRAW_ORIGINAL);
}

static int64_t scale_sampled_step(int32_t step, uint64_t divisor)
{
    if (step >= INT16_MIN && step <= INT16_MAX && divisor <= INT32_MAX)
        return (step * 65536) / (int32_t)divisor;
    if (divisor > INT64_MAX) return 0;
    return (int64_t)step * 65536 / (int64_t)divisor;
}

bool xtr_road_project_sampled_line(XtrRoadView view, XtrProjectionRow row, unsigned width, bool half_step,
                                   unsigned samples, unsigned output_height, XtrRoadLine *line)
{
    enum { fraction = 8, unit = 1 << fraction, tile = 1 << (14 + fraction) };
    if (!row.reciprocal || !width || !output_height || !samples) return false;
    /* Keep the original native focal scale. A regular source sample spans
       256/output_height of a screen-height unit, or double in short splits. */
    const uint64_t divisor = (uint64_t)output_height * samples;
    const int32_t base_x = (int32_t)signed_long(perspective_step(view.direction_x, row.reciprocal, half_step));
    const int32_t base_z = (int32_t)signed_long(perspective_step(view.direction_z, row.reciprocal, half_step));
    const int64_t step_x = scale_sampled_step(base_x, divisor);
    const int64_t step_z = scale_sampled_step(base_z, divisor);
    const int64_t x = ((int64_t)view.center_x - signed_long(asr_long(view.direction_x * row.distance, 8))) *
                      unit - step_z * (width / 2u);
    const int64_t z = ((int64_t)view.center_z - signed_long(asr_long(view.direction_z * row.distance, 8))) *
                      unit + step_x * (width / 2u);
    const uint32_t local_x = (uint32_t)((uint64_t)x & (tile - 1));
    const uint32_t local_z = (uint32_t)((uint64_t)z & (tile - 1));
    *line = (XtrRoadLine){.step_x = (uint32_t)step_x, .step_z = (uint32_t)step_z,
                          .local_x = local_x * 4u, .local_z = local_z,
                          .tile_x = (int32_t)(view.tile_x + (x - local_x) / tile),
                          .tile_z = (int32_t)(view.tile_z + (z - local_z) / tile), .extra_fraction = fraction};
    return true;
}
