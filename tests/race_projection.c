#include "race_projection.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    static const struct {
        uint16_t x, z, basis_x, basis_z, width;
        uint32_t distance, scale;
        bool half_step;
        XtrRoadLine expected;
    } cases[] = {
        {321, 1023, 12000, (uint16_t)-776, 320, 0x12000, 0x400, false,
         {0xbb0u, 0xffffff30u, 50304, 7200, 0xffff0003u, 0x1683u, 0x1013fu}},
        {0, 0, (uint16_t)-16384, 16384, 160, 0x30000, 0x110, true,
         {0xffffe1e2u, 0x1e1eu, 23680, 5920, 0xffffffe6u, 0xffffe6e6u, 0x3009fu}},
        {5, 63, 0, (uint16_t)-32768, 320, 0x20000, 0x1000, false,
         {0, 0xfffff800u, 5632, 16256, 0x14u, 0x814u, 0x2013fu}},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const XtrRoadView view = xtr_road_view(cases[i].x, cases[i].z, cases[i].basis_x, cases[i].basis_z);
        const XtrRoadLine e = cases[i].expected;
        XtrRoadLine line;
        if (!xtr_road_project_line(view, cases[i].distance, cases[i].scale, cases[i].width,
                                   cases[i].half_step, &line) ||
            line.step_x != e.step_x || line.step_z != e.step_z ||
            line.local_x != e.local_x || line.local_z != e.local_z ||
            line.column != e.column || line.tile_slot != e.tile_slot || line.pixel_counter != e.pixel_counter) {
            fprintf(stderr, "road scanline %u differs\n", i);
            return EXIT_FAILURE;
        }
    }
    if (!xtr_road_has_line(0x36fffu) || xtr_road_has_line(0x37000u) || !xtr_road_has_line(UINT32_MAX))
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
