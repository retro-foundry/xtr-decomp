#include "race_drivers.h"
#include "race_ai.h"
#include "race_ai_route.h"
#include "race_driver_input.h"
#include "race_ram.h"

enum {
    LINK_ACTIVE = 0x8e1414, LINK_ORDER = 0x8e1416, FIRST_COUNT = 0x8e1418,
    SECOND_COUNT = 0x8e141a, LOCAL_COUNT = 0x8e141c, CAR_COUNT = 0x8e1422,
    RACE_TICKS = 0x8e14b6, AI_INTERVAL = 0x8e153a, CARS = 0x8e16da, CAR_STRIDE = 0xe2,
    ROUTE_COUNT = 0x8e1fa0, ROUTE_GATES = 0x8e1fc2, ANGLES = 0x8e38bc,
    EFFECT_OWNER = 0x903b1a, EFFECT_TIMER = 0x903b1c, LINK_CONTROLS = 0x90ceda,
    ITEMS_LOCKED = 0x90d730, CONTROL_BYTES = 0x912c1e, RANDOM_SEED = 0x91cd88,
    CAR_ITEM = 0x20, CAR_ICON = 0x2c, STEER_STEP = 0x4c, STEER_CAP = 0x4e, HEADING = 0x5d,
    SPEED = 0x64, POS_X = 0x6c, POS_Z = 0x70, DECK = 0xba, NODE = 0xbe, TARGET_X = 0xc0,
    TARGET_Z = 0xc2, LANE = 0xc4, LANE_RANGE = 0xc6, CONFIDENCE = 0xc8, REVERSE_TICKS = 0xca,
    GATE_TICKS = 0xcc, ITEM_CHANCE = 0xce,
};

typedef struct {
    XtrEffectMemory memory;
    uint32_t gates, car;
} RouteTables;

static XtrAiGate read_gate(void *context, uint16_t index)
{
    const RouteTables *t = context;
    const uint32_t at = t->gates + xtr_ram_word_index((uint16_t)(index * 2u)) * 8u;
    const XtrEffectMemory m = t->memory;
    return (XtrAiGate){
        xtr_ram_read16(m, at), xtr_ram_read16(m, at + 2), xtr_ram_read16(m, at + 4),
        xtr_ram_read16(m, at + 6), xtr_ram_read16(m, at + 8), xtr_ram_read16(m, at + 10),
        xtr_ram_read32(m, at + 12),
    };
}

static uint8_t read_item(void *context, uint16_t index)
{
    const RouteTables *t = context;
    return xtr_ram_read8(t->memory, xtr_ram_read32(t->memory, t->car + DECK) + index);
}

static uint16_t read_angle(void *context, int32_t offset)
{
    return xtr_ram_read16(*(const XtrEffectMemory *)context, ANGLES + (uint32_t)offset);
}

static void write_control(void *context, uint16_t slot, uint8_t controls)
{
    xtr_ram_write8(*(const XtrEffectMemory *)context, CONTROL_BYTES + xtr_ram_word_index(slot), controls);
}

static uint16_t update_route(XtrEffectMemory m, uint32_t car, uint16_t nodes, XtrRaceDriverStats *trace)
{
    RouteTables tables = {m, xtr_ram_read32(m, ROUTE_GATES), car};
    XtrAiRoute route = {
        .car_x = xtr_ram_read16(m, car + POS_X), .car_z = xtr_ram_read16(m, car + POS_Z),
        .node = xtr_ram_read16(m, car + NODE), .node_count = nodes,
        .lane = xtr_ram_read16(m, car + LANE), .lane_range = xtr_ram_read16(m, car + LANE_RANGE),
        .route_confidence = xtr_ram_read16(m, car + CONFIDENCE),
        .reverse_ticks = xtr_ram_read16(m, car + REVERSE_TICKS), .gate_ticks = xtr_ram_read16(m, car + GATE_TICKS),
        .item = xtr_ram_read16(m, car + CAR_ITEM), .item_chance = xtr_ram_read16(m, car + ITEM_CHANCE),
        .race_ticks = xtr_ram_read32(m, RACE_TICKS), .seed = xtr_ram_read32(m, RANDOM_SEED),
        .items_locked = xtr_ram_read16(m, ITEMS_LOCKED) != 0,
    };
    const XtrAiRouteAction action = xtr_ai_route(&route, read_gate, read_item, &tables);
    if (trace) {
        trace->gate_advances += action == XTR_AI_ADVANCE_GATE;
        trace->recoveries += action == XTR_AI_RECOVER_ROUTE;
        trace->items += (route.controls & 16u) != 0;
    }
    xtr_ram_write16(m, car + GATE_TICKS, route.gate_ticks);
    if (route.replace_item) {
        xtr_ram_write16(m, car + CAR_ITEM, route.item);
        xtr_ram_write16(m, car + CAR_ICON, route.item);
    }
    if (action == XTR_AI_ADVANCE_GATE) xtr_ram_write16(m, car + NODE, route.node);
    if (action != XTR_AI_HOLD_TARGET) {
        xtr_ram_write16(m, car + TARGET_X, route.target_x);
        xtr_ram_write16(m, car + TARGET_Z, route.target_z);
        xtr_ram_write16(m, car + LANE, route.lane);
        xtr_ram_write16(m, car + CONFIDENCE, route.route_confidence);
        xtr_ram_write16(m, car + REVERSE_TICKS, route.reverse_ticks);
        xtr_ram_write32(m, RANDOM_SEED, route.seed);
    }
    return route.controls;
}

static uint8_t drive_ai(XtrEffectMemory m, uint32_t car, uint16_t controls)
{
    const uint16_t bearing = xtr_ai_bearing(xtr_ram_read16(m, car + POS_X), xtr_ram_read16(m, car + POS_Z),
                                          xtr_ram_read16(m, car + TARGET_X), xtr_ram_read16(m, car + TARGET_Z),
                                          read_angle, &m);
    const XtrAiDrive drive = xtr_ai_drive(bearing, xtr_ram_read16(m, car + HEADING),
                                            xtr_ram_read16(m, car + SPEED), xtr_ram_read16(m, car + STEER_CAP),
                                            xtr_ram_read16(m, car + REVERSE_TICKS), controls);
    if (drive.set_steering) xtr_ram_write16(m, car + STEER_STEP, drive.steering);
    if (drive.set_reverse_ticks) xtr_ram_write16(m, car + REVERSE_TICKS, drive.reverse_ticks);
    return (uint8_t)drive.controls;
}

static void update_opponents(XtrEffectMemory m, XtrDriverSlots slots, XtrRaceDriverStats *trace)
{
    if (slots.next_slot & 0x8000u) return;
    const uint16_t nodes = xtr_ram_read16(m, ROUTE_COUNT);
    if (!nodes) return;
    uint16_t interval = xtr_ram_read16(m, AI_INTERVAL);
    const bool due = xtr_ai_update_due(&interval);
    xtr_ram_write16(m, AI_INTERVAL, interval);
    if (!due) return;

    uint32_t car = CARS + CAR_STRIDE * slots.cars_written;
    do {
        const uint16_t controls = update_route(m, car, nodes, trace);
        write_control(&m, slots.next_slot, drive_ai(m, car, controls));
        car += CAR_STRIDE;
    } while (slots.next_slot--);
}

static void update_reversed_steering(XtrEffectMemory m, XtrDriverInputs input)
{
    const uint16_t owner = xtr_ram_read16(m, EFFECT_OWNER);
    if (owner & 0x8000u) return;
    const uint16_t last_player = (uint16_t)(input.link_first_count + input.link_second_count - 1u);
    uint16_t ticks = xtr_ram_read16(m, EFFECT_TIMER);
    if (last_player) {
        uint32_t slot = CONTROL_BYTES - 1u + xtr_ram_word_index(input.car_count);
        for (uint32_t player = 0; player <= last_player; ++player, --slot)
            if (player != owner)
                xtr_ram_write8(m, slot, xtr_reverse_driver_steering(xtr_ram_read8(m, slot)));
    }
    const bool expired = xtr_steering_effect_expired(last_player, &ticks);
    if (last_player) xtr_ram_write16(m, EFFECT_TIMER, ticks);
    if (expired) {
        xtr_ram_write16(m, EFFECT_OWNER, UINT16_MAX);
        const uint32_t car = CARS + xtr_ram_word_index((uint16_t)(owner * CAR_STRIDE));
        xtr_ram_write16(m, car + CAR_ICON, 0);
        xtr_ram_write16(m, car + CAR_ITEM, 0);
    }
}

void xtr_race_drivers_update(XtrEffectMemory m, uint32_t local_controls, XtrRaceDriverStats *trace)
{
    const bool linked = xtr_ram_read16(m, LINK_ACTIVE) != 0;
    const XtrDriverInputs input = {
        .car_count = xtr_ram_read16(m, CAR_COUNT), .local_count = xtr_ram_read16(m, LOCAL_COUNT),
        .link_first_count = xtr_ram_read16(m, FIRST_COUNT), .link_second_count = xtr_ram_read16(m, SECOND_COUNT),
        .local_controls = local_controls, .link_controls = linked ? xtr_ram_read32(m, LINK_CONTROLS) : 0,
        .link_active = linked, .link_remote_first = linked && xtr_ram_read16(m, LINK_ORDER) != 0,
    };
    update_opponents(m, xtr_route_driver_inputs(&input, write_control, &m), trace);
    update_reversed_steering(m, input);
}
