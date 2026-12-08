#ifndef XTR_RACE_WALL_H
#define XTR_RACE_WALL_H

#include <stdbool.h>
#include <stdint.h>
#include "race_motion.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint16_t x, z; } XtrWallPoint;
typedef struct {
    XtrWallPoint proposed, previous;
    uint32_t first_cell;
    uint32_t pending[4];
    unsigned pending_words;
} XtrWallSweep;

XtrWallSweep xtr_wall_sweep(uint32_t grid, XtrRacePosition proposed, XtrRacePosition previous);

typedef struct {
    XtrWallPoint start, end;
    uint16_t max_x, max_z;
} XtrWall;

typedef struct {
    bool hit;
    bool extend;
    uint32_t wall_fraction;
    uint32_t denominator;
    uint32_t wall_fraction_product;
    uint16_t x_from_wall;
} XtrWallContact;

XtrWallContact xtr_wall_contact(XtrWallPoint proposed, XtrWallPoint previous, XtrWall wall);

typedef enum {
    XTR_WALL_GATE_BEFORE,
    XTR_WALL_GATE_AFTER,
    XTR_WALL_GATE_ADVANCE
} XtrWallGate;

typedef enum {
    XTR_WALL_REBOUND,
    XTR_WALL_STOP,
    XTR_WALL_RESET
} XtrWallResponse;

typedef struct {
    uint16_t speed;
    uint16_t residual;
    uint16_t contact_counter;
} XtrWallRebound;

XtrWallGate xtr_wall_gate(uint8_t checkpoint, uint8_t first, uint8_t end);
XtrWallResponse xtr_wall_response(uint32_t context);
XtrWallRebound xtr_wall_rebound(uint16_t speed, uint16_t contact_counter);

#ifdef __cplusplus
}
#endif

#endif
