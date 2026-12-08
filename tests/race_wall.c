#include "race_wall.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)
#define POINT(x, z) ((XtrWallPoint){(uint16_t)(x), (uint16_t)(z)})
#define POS(x, z) ((XtrRacePosition){(uint32_t)(x) << 17, (uint32_t)(z) << 17})

int main(void)
{
    const uint32_t grid = 0x2000;
    XtrWallSweep sweep = xtr_wall_sweep(grid, POS(20, 1030), POS(10, 1024));
    CHECK(sweep.first_cell == grid && sweep.pending_words == 1 && !sweep.pending[0]);
    CHECK(sweep.proposed.x == 20 && sweep.previous.z == 1024);
    sweep = xtr_wall_sweep(grid, POS(260, 1030), POS(10, 1024));
    CHECK(sweep.first_cell == grid && sweep.pending_words == 2 && sweep.pending[0] == grid + 16);
    sweep = xtr_wall_sweep(grid, POS(260, 1280), POS(10, 1024));
    CHECK(sweep.pending_words == 4 && sweep.pending[0] == grid + 0x210);
    CHECK(sweep.pending[1] == grid + 0x200 && sweep.pending[2] == grid + 0x10 && !sweep.pending[3]);
    sweep = xtr_wall_sweep(grid, POS(10, 1024), POS(260, 1280));
    CHECK(sweep.first_cell == grid + 0x210 && sweep.pending[0] == grid);
    CHECK(sweep.pending[1] == grid + 0x200 && sweep.pending[2] == grid + 0x10);
    sweep = xtr_wall_sweep(grid, POS(10, 1280), POS(260, 1024));
    CHECK(sweep.pending_words == 4 && sweep.pending[0] == grid + 0x200);
    CHECK(sweep.pending[1] == grid + 0x210 && sweep.pending[2] == grid);
    sweep = xtr_wall_sweep(grid, POS(0, 1023), POS(0, 1023));
    CHECK(sweep.first_cell == grid - 0x200 && !sweep.pending[0]);

    const XtrWall vertical = {POINT(5, 0), POINT(5, 10), 5, 10};
    XtrWallContact hit = xtr_wall_contact(POINT(10, 5), POINT(0, 5), vertical);
    CHECK(hit.hit && hit.wall_fraction == (uint32_t)-50 && hit.denominator == (uint32_t)-100 && hit.extend);
    hit = xtr_wall_contact(POINT(0, 5), POINT(10, 5), vertical);
    CHECK(hit.hit && hit.wall_fraction == 50 && hit.denominator == 100 && hit.extend);
    CHECK(xtr_wall_contact(POINT(5, 0), POINT(0, 0), vertical).hit);
    CHECK(xtr_wall_contact(POINT(0, 10), POINT(5, 10), vertical).hit);
    CHECK(!xtr_wall_contact(POINT(4, 5), POINT(0, 5), vertical).hit);
    CHECK(!xtr_wall_contact(POINT(10, 11), POINT(0, 11), vertical).hit);
    CHECK(!xtr_wall_contact(POINT(5, 5), POINT(5, 8), vertical).hit);
    const XtrWall diagonal = {POINT(-4, -4), POINT(4, 4), 4, 4};
    CHECK(xtr_wall_contact(POINT(4, -4), POINT(-4, 4), diagonal).hit);
    CHECK(!xtr_wall_contact(POINT(0, 1), POINT(2, 4), diagonal).hit);
    CHECK(!xtr_wall_contact(POINT(-2, 0), POINT(-2, -1), diagonal).hit);

    CHECK(xtr_wall_gate(4, 5, 8) == XTR_WALL_GATE_BEFORE);
    CHECK(xtr_wall_gate(5, 5, 8) == XTR_WALL_GATE_ADVANCE);
    CHECK(xtr_wall_gate(7, 5, 8) == XTR_WALL_GATE_ADVANCE);
    CHECK(xtr_wall_gate(8, 5, 8) == XTR_WALL_GATE_AFTER);
    CHECK(xtr_wall_gate(0xff, 0xfd, 5) == XTR_WALL_GATE_ADVANCE);
    CHECK(xtr_wall_response(0) == XTR_WALL_REBOUND);
    CHECK(xtr_wall_response(UINT32_MAX) == XTR_WALL_STOP);
    CHECK(xtr_wall_response(UINT32_MAX - 1) == XTR_WALL_RESET);

    XtrWallRebound rebound = xtr_wall_rebound(2049, 15);
    CHECK(rebound.speed == 1024 && rebound.residual == 1537 && rebound.contact_counter == 12);
    rebound = xtr_wall_rebound((uint16_t)-2049, 5);
    CHECK(rebound.speed == (uint16_t)-1025 && rebound.residual == 2562 && rebound.contact_counter == 2);
    rebound = xtr_wall_rebound(1, 1);
    CHECK(!rebound.speed && rebound.residual == 512 && rebound.contact_counter == 0xfffeu);
    rebound = xtr_wall_rebound(0x8000u, 3);
    CHECK(rebound.speed == (uint16_t)-16384 && rebound.residual == 8704 && !rebound.contact_counter);
    return EXIT_SUCCESS;
}
