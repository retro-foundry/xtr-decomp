#include "race_ai_route.h"
#include "race_random.h"

static int signed_word(uint16_t word)
{
    return (word & 0x8000u) ? (int)word - 0x10000 : word;
}

static bool crossed_gate(const XtrAiGate *gate, uint16_t car_x, uint16_t car_z)
{
    const int x = car_x >> 1, z = car_z >> 1;
    const int32_t z_term = (int32_t)z * signed_word(gate->z_weight);
    if (!z_term) {
        const int difference = signed_word(gate->z1) < signed_word(gate->z2) ?
                               x - gate->x1 : gate->x1 - x;
        return signed_word((uint16_t)difference) < 0;
    }
    const int32_t x_term = (int32_t)x * signed_word(gate->x_weight);
    const uint32_t side = (uint32_t)x_term - (uint32_t)z_term + gate->intercept;
    return (side & UINT32_C(0x80000000)) != 0;
}

/* Inline draws did not clear the low word before their final swap, unlike
 * the general callable RNG. For range zero they use the high seed word. */
static uint16_t inline_draw(uint32_t *seed, uint16_t range)
{
    const uint16_t draw = xtr_race_random(seed, range);
    return range ? draw : (uint16_t)(*seed >> 16);
}

static uint16_t lane_position(uint16_t first, uint16_t second, uint16_t lane)
{
    const int32_t product = (int32_t)signed_word((uint16_t)(first - second)) * signed_word(lane);
    const int word = signed_word((uint16_t)product);
    const int offset = word < 0 ? (word - 7) / 8 : word / 8;
    return (uint16_t)(first - offset);
}

XtrAiRouteAction xtr_ai_route(XtrAiRoute *racer, XtrAiReadGate read_gate,
                              XtrAiReadItem read_item, void *context)
{
    --racer->gate_ticks;
    racer->controls = 1;
    racer->replace_item = false;
    XtrAiGate gate = read_gate(context, racer->node);
    XtrAiRouteAction action;
    if (signed_word(racer->route_confidence) < 0) {
        action = XTR_AI_RECOVER_ROUTE;
        racer->lane = inline_draw(&racer->seed, 1) ? 10 : 0;
        if (signed_word(racer->reverse_ticks) >= 0)
            racer->reverse_ticks = UINT16_MAX;
        else if (racer->race_ticks >= 400 && racer->race_ticks < UINT32_C(0x80000000))
            racer->reverse_ticks = (uint16_t)(30u + inline_draw(&racer->seed, 20));
    } else {
        if (!crossed_gate(&gate, racer->car_x, racer->car_z))
            return XTR_AI_HOLD_TARGET;
        action = XTR_AI_ADVANCE_GATE;
        if (!inline_draw(&racer->seed, racer->item_chance) && !racer->items_locked) {
            if (racer->item == 0) {
                const uint16_t index = xtr_race_random(&racer->seed, 39);
                racer->item = read_item(context, index);
                racer->replace_item = true;
                racer->controls |= 16;
            } else if (racer->item == 18) {
                racer->controls |= 16;
            }
        }
        racer->gate_ticks = 250;
        racer->reverse_ticks = UINT16_MAX;
        racer->node = (uint16_t)((racer->node & 0x7fffu) + 1);
        if (racer->node == racer->node_count)
            racer->node = 0;
        const uint16_t range = (uint16_t)(racer->lane_range + 60u);
        const uint16_t lane = (uint16_t)(inline_draw(&racer->seed, range) - 60u);
        if (signed_word(lane) >= 0) {
            const int change = signed_word((uint16_t)(lane - racer->lane));
            if (change) racer->lane = (uint16_t)(racer->lane + (change < 0 ? -1 : 1));
        }
        gate = read_gate(context, racer->node);
    }

    racer->target_x = lane_position(gate.x1, gate.x2, racer->lane);
    racer->target_z = lane_position(gate.z1, gate.z2, racer->lane);
    racer->route_confidence = 24;
    return action;
}
