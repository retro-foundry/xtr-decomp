#ifndef XTR_CUP_GRID_H
#define XTR_CUP_GRID_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint32_t source_offset, target_offset; } XtrCupDriverCopy;
typedef struct { uint32_t driver; uint16_t points; } XtrCupPlace;

uint32_t xtr_cup_variant_offset(uint16_t cup, uint16_t round, uint16_t preset_set, uint16_t seat);
XtrCupDriverCopy xtr_cup_driver_copy(uint16_t seat, uint8_t variant);
void xtr_reverse_grid(uint16_t *order, size_t count);
void xtr_sort_cup_points(XtrCupPlace *order, size_t count);

#ifdef __cplusplus
}
#endif

#endif
