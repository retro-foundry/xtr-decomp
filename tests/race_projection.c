#include "race_projection.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    static const struct {
        uint16_t camera, horizon, width, height;
        bool tall;
        uint16_t road, sky;
        uint32_t offset, first, reciprocal, last_floor, first_hidden;
    } profiles[] = {
        {90, 192, 320, 256, true, 179, 76, 57600, 15872, 0x4210, 211163, 227367},
        {45, 84, 320, 256, true, 78, 177, 25280, 18066, 0x3a0a, 211163, 246272},
        {45, 64, 160, 128, false, 61, 66, 9920, 12032, 0x5726, 184832, 246272},
    };
    XtrProjectionRow table[XTR_PROJECTION_MAX_HORIZON];
    XtrHorizonProjection projection;
    for (unsigned i = 0; i < sizeof profiles / sizeof *profiles; ++i) {
        if (!xtr_rebuild_road_projection(profiles[i].camera, profiles[i].horizon, profiles[i].tall,
                                        profiles[i].width, profiles[i].height, table, &projection) ||
            projection.road_rows != profiles[i].road || projection.sky_rows != profiles[i].sky ||
            projection.last_row != profiles[i].height - 1 || projection.cutoff_offset != profiles[i].offset ||
            table[0].distance != profiles[i].first || table[0].reciprocal != profiles[i].reciprocal ||
            table[profiles[i].road - 1].distance != profiles[i].last_floor ||
            table[profiles[i].road].distance != profiles[i].first_hidden) {
            fprintf(stderr, "road projection profile %u differs\n", i);
            return EXIT_FAILURE;
        }
    }
    if (!xtr_rebuild_road_projection(10, 2, false, 320, 256, table, &projection) ||
        projection.road_rows != 1 || projection.cutoff_offset != 640 ||
        xtr_rebuild_road_projection(10, 1, false, 320, 256, table, &projection))
        return EXIT_FAILURE;

    static const struct {
        uint16_t x, z, basis_x, basis_z, width;
        uint32_t distance, scale;
        bool half_step;
        XtrRoadLine expected;
    } cases[] = {
        {321, 1023, 12000, (uint16_t)-776, 320, 0x12000, 0x400, false,
         {0xbb0u, 0xffffff30u, 50304, 7200, 0x1683u}},
        {0, 0, (uint16_t)-16384, 16384, 160, 0x30000, 0x110, true,
         {0xffffe1e2u, 0x1e1eu, 23680, 5920, 0xe6e6u}},
        {5, 63, 0, (uint16_t)-32768, 320, 0x20000, 0x1000, false,
         {0, 0xfffff800u, 5632, 16256, 0x814u}},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const XtrRoadView view = xtr_road_view(cases[i].x, cases[i].z, cases[i].basis_x, cases[i].basis_z);
        const XtrRoadLine e = cases[i].expected;
        XtrRoadLine line;
        if (!xtr_road_project_line(view, cases[i].distance, cases[i].scale, cases[i].width,
                                   cases[i].half_step, &line) ||
            line.step_x != e.step_x || line.step_z != e.step_z ||
            line.local_x != e.local_x || line.local_z != e.local_z ||
            line.tile_slot != e.tile_slot) {
            fprintf(stderr, "road scanline %u differs\n", i);
            return EXIT_FAILURE;
        }
    }
    if (!xtr_road_has_line(0x36fffu) || xtr_road_has_line(0x37000u) || !xtr_road_has_line(UINT32_MAX))
        return EXIT_FAILURE;
    const XtrProjectionRow base = xtr_road_sample_depth(90, 192, true, 30, 256, 256);
    const XtrProjectionRow same_ray = xtr_road_sample_depth(90, 192, true, 60, 256, 512);
    const XtrProjectionRow between = xtr_road_sample_depth(90, 192, true, 61, 256, 512);
    if (base.distance != same_ray.distance || base.reciprocal != same_ray.reciprocal ||
        between.distance <= base.distance ||
        between.distance >= xtr_road_sample_depth(90, 192, true, 31, 256, 256).distance) {
        fprintf(stderr, "higher-resolution depth did not sample between original scanlines\n");
        return EXIT_FAILURE;
    }
    const XtrProjectionRow far = xtr_road_sample_depth_range(90, 192, true, 185, 256, 256, XTR_DRAW_EXTENDED);
    if (xtr_road_sample_depth(90, 192, true, 185, 256, 256).distance ||
        far.distance != ((90u << 15) / 7u + 0x200u) || !far.reciprocal ||
        xtr_road_sample_depth_range(90, 192, true, 186, 256, 256, XTR_DRAW_EXTENDED).distance ||
        xtr_road_sample_depth_range(90, 192, true, 30, 256, 256, XTR_DRAW_EXTENDED).distance != base.distance) {
        fprintf(stderr, "extended road cutoff moved the original projection or failed to add far rows\n");
        return EXIT_FAILURE;
    }
    const XtrProjectionRow course = xtr_road_sample_depth_range(20, 192, true, 809, 256, 1080, XTR_DRAW_FULL);
    if (course.distance != ((20u << 15) * 1080u / 256u + 0x200u) || course.distance < 10240u * 256u ||
        xtr_road_sample_depth_range(20, 192, true, 810, 256, 1080, XTR_DRAW_FULL).distance ||
        xtr_road_sample_depth_range(90, 192, true, 809, 256, 1080, XTR_DRAW_FULL).distance ||
        xtr_road_sample_depth_range(90, 192, true, 30, 256, 256, XTR_DRAW_FULL).distance != base.distance) {
        fprintf(stderr, "full course view cannot sample past the map diagonal safely\n");
        return EXIT_FAILURE;
    }
    const unsigned heights[] = {0, 1, 20, 90, UINT16_MAX};
    for (unsigned i = 0; i < sizeof heights / sizeof *heights; ++i) {
        for (XtrDrawDistance range = XTR_DRAW_ORIGINAL; range <= XTR_DRAW_FULL; ++range) {
            unsigned road = 0, classic = 0;
            for (; road < 1080; ++road) {
                const XtrProjectionRow row = xtr_road_sample_depth_range(heights[i], 192, true,
                    road, 256, 1080, range);
                if (!row.distance) break;
                if (xtr_road_has_line(row.distance)) ++classic;
            }
            if (road != xtr_road_sampled_rows(heights[i], 192, true, 256, 1080, range, false) ||
                classic != xtr_road_sampled_rows(heights[i], 192, true, 256, 1080, range, true)) {
                fprintf(stderr, "sampled road cutoff differs at height %u, range %d\n", heights[i], range);
                return EXIT_FAILURE;
            }
        }
    }
    return EXIT_SUCCESS;
}
