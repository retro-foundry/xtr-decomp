#include "race_ai_route.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct { unsigned gate_reads, item_reads; } Fixture;

static XtrAiGate gate(void *context, uint16_t node)
{
    static const XtrAiGate gates[] = {
        {100, 100, 100, 120, 0, 0, 0},
        {200, 200, 216, 240, 2, 3, 12},
    };
    ++((Fixture *)context)->gate_reads;
    if (node >= sizeof gates / sizeof *gates) abort();
    return gates[node];
}

static uint8_t item(void *context, uint16_t index)
{
    ++((Fixture *)context)->item_reads;
    if (index != 16) abort();
    return 7;
}

static void expect(bool equal, const char *name)
{
    if (!equal) {
        fprintf(stderr, "AI route case %s differs\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    Fixture seen = {0};
    const XtrAiRoute initial = {
        .car_x = 198, .car_z = 200, .node_count = 2,
        .target_x = 33, .target_z = 44, .lane = 2, .lane_range = 120,
        .route_confidence = 24, .reverse_ticks = UINT16_MAX,
        .gate_ticks = 3, .item_chance = 1,
    };
    XtrAiRoute r = initial;
    r.car_x = 200; /* Exactly on the gate is not crossing. */
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_HOLD_TARGET &&
           r.node == 0 && r.gate_ticks == 2 && r.seed == 0 &&
           r.target_x == 33 && r.target_z == 44 && r.controls == 1 &&
           seen.gate_reads == 1 && seen.item_reads == 0, "hold gate");

    seen = (Fixture){0};
    r = initial;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_ADVANCE_GATE &&
           r.node == 1 && r.lane == 3 && r.target_x == 206 && r.target_z == 215 &&
           r.item == 7 && r.replace_item && r.controls == 17 && r.gate_ticks == 250 &&
           r.route_confidence == 24 && r.reverse_ticks == UINT16_MAX &&
           r.seed == UINT32_C(0x32f9c999) && seen.gate_reads == 2 &&
           seen.item_reads == 1, "advance and draw item");

    seen = (Fixture){0};
    r = initial;
    r.node = 1;
    r.car_x = 20;
    r.item = 18;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_ADVANCE_GATE &&
           r.node == 0 && r.lane == 2 && r.target_x == 100 && r.target_z == 105 &&
           r.controls == 17 && !r.replace_item && r.seed == UINT32_C(0xaab24129) &&
           seen.item_reads == 0, "weighted gate, wrap and use held item");

    r = initial;
    r.node = 1;
    r.car_x = 402;
    r.car_z = 1; /* A zero coordinate also takes the vertical gate branch. */
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_HOLD_TARGET &&
           r.node == 1 && r.seed == 0, "zero z product");

    r = initial;
    r.item_chance = 0;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_ADVANCE_GATE &&
           r.controls == 1 && !r.replace_item && r.seed == UINT32_C(0x74792029),
           "zero range inline draw");

    r = initial;
    r.items_locked = true;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_ADVANCE_GATE &&
           r.controls == 1 && !r.replace_item && r.seed == UINT32_C(0xaab24129),
           "global item lock still advances draw");

    r = initial;
    r.node = 1;
    r.route_confidence = UINT16_MAX;
    r.race_ticks = 399;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_RECOVER_ROUTE &&
           r.node == 1 && r.gate_ticks == 2 && r.route_confidence == 24 &&
           r.target_x == 200 && r.target_z == 200 && r.lane == 0 &&
           r.reverse_ticks == UINT16_MAX && r.seed == UINT32_C(0x652d5853),
           "early recovery");
    r.route_confidence = UINT16_MAX;
    r.race_ticks = 400;
    r.seed = 0;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_RECOVER_ROUTE &&
           r.reverse_ticks == 31 && r.seed == UINT32_C(0xd22e1912),
           "late recovery");
    r.route_confidence = UINT16_MAX;
    r.seed = 0;
    expect(xtr_ai_route(&r, gate, item, &seen) == XTR_AI_RECOVER_ROUTE &&
           r.reverse_ticks == UINT16_MAX && r.seed == UINT32_C(0x652d5853),
           "cancel reverse");
    return EXIT_SUCCESS;
}
