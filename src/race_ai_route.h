#ifndef XTR_RACE_AI_ROUTE_H
#define XTR_RACE_AI_ROUTE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t x1, z1, x2, z2;
    uint16_t z_weight, x_weight;
    uint32_t intercept;
} XtrAiGate;

typedef XtrAiGate (*XtrAiReadGate)(void *context, uint16_t node);
typedef uint8_t (*XtrAiReadItem)(void *context, uint16_t index);

typedef struct {
    uint16_t car_x, car_z;
    uint16_t node, node_count;
    uint16_t target_x, target_z;
    uint16_t lane, lane_range;
    uint16_t route_confidence, reverse_ticks, gate_ticks;
    uint16_t item, item_chance;
    uint16_t controls;
    uint32_t race_ticks, seed;
    bool items_locked;
    bool replace_item;
} XtrAiRoute;

typedef enum {
    XTR_AI_HOLD_TARGET,
    XTR_AI_ADVANCE_GATE,
    XTR_AI_RECOVER_ROUTE
} XtrAiRouteAction;

/* Updates one computer car on an active AI decision field. */
XtrAiRouteAction xtr_ai_route(XtrAiRoute *racer, XtrAiReadGate read_gate,
                              XtrAiReadItem read_item, void *context);

#ifdef __cplusplus
}
#endif

#endif
