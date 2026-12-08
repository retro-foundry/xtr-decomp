#ifndef XTR_RACE_WALL_H
#define XTR_RACE_WALL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint16_t x, z; } XtrWallPoint;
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

#ifdef __cplusplus
}
#endif

#endif
