#ifndef XTR_RACE_OBJECT_MOTION_H
#define XTR_RACE_OBJECT_MOTION_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_COURSE_PROTOTYPE_BYTES = 36, XTR_COURSE_SHAPE_HEADER_BYTES = 8 };

typedef struct {
    uint16_t height, secondary_word;
    bool secondary_written, height_register_reset, carry;
} XtrPrototypeTick;

typedef enum {
    XTR_SHAPE_WAIT, XTR_SHAPE_ADVANCE, XTR_SHAPE_WRAP,
} XtrShapeAction;

typedef struct {
    uint16_t frame;
    XtrShapeAction action;
    bool carry;
} XtrShapeTick;

XtrPrototypeTick xtr_tick_course_prototype(uint8_t prototype[XTR_COURSE_PROTOTYPE_BYTES], bool carry);
XtrShapeTick xtr_tick_course_shape(uint8_t header[XTR_COURSE_SHAPE_HEADER_BYTES]);

#ifdef __cplusplus
}
#endif
#endif
