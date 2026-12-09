#include "race_object_motion.h"

#include <stdlib.h>

static uint16_t word(const uint8_t *entry, unsigned offset)
{
    return (uint16_t)((uint16_t)entry[offset] << 8 | entry[offset + 1]);
}

static void store(uint8_t *entry, unsigned offset, uint16_t value)
{
    entry[offset] = (uint8_t)(value >> 8);
    entry[offset + 1] = (uint8_t)value;
}

int main(void)
{
    uint8_t prototype[XTR_COURSE_PROTOTYPE_BYTES] = {0};
    store(prototype, 0, (uint16_t)-3);
    store(prototype, 2, (uint16_t)-5);
    store(prototype, 4, 7);
    store(prototype, 6, (uint16_t)-2);
    store(prototype, 8, 6);
    store(prototype, 10, 2);
    store(prototype, 12, 7);
    store(prototype, 14, 3);
    store(prototype, 16, 6);
    store(prototype, 18, 8);
    store(prototype, 20, 2);
    store(prototype, 22, 3);
    store(prototype, 26, 0x1234);

    XtrPrototypeTick tick = xtr_tick_course_prototype(prototype, false);
    if (word(prototype, 0) != (uint16_t)-5 || word(prototype, 6) != 2 ||
        word(prototype, 8) != 7 || word(prototype, 14) != (uint16_t)-3 ||
        tick.height != 8 || tick.secondary_word != 2 || !tick.secondary_written ||
        word(prototype, 20) != 2 || tick.height_register_reset || tick.carry)
        return EXIT_FAILURE;
    tick = xtr_tick_course_prototype(prototype, false);
    if (tick.height != 8 || word(prototype, 20) != (uint16_t)-2 || !tick.carry)
        return EXIT_FAILURE;
    if (xtr_tick_course_prototype(prototype, true).height != 5 ||
        xtr_tick_course_prototype(prototype, true).height != 2)
        return EXIT_FAILURE;
    tick = xtr_tick_course_prototype(prototype, false);
    if (tick.height != 0xffba || word(prototype, 20) != 2 || !tick.height_register_reset || !tick.carry)
        return EXIT_FAILURE;
    store(prototype, 16, 0xffff);
    tick = xtr_tick_course_prototype(prototype, false);
    if (tick.height || !tick.carry || word(prototype, 26) != 0x1234)
        return EXIT_FAILURE;

    uint8_t shape[XTR_COURSE_SHAPE_HEADER_BYTES] = {0, 3, 0, 2, 0, 5, 0, 1};
    const XtrShapeTick wrap = xtr_tick_course_shape(shape);
    if (wrap.action != XTR_SHAPE_WRAP || wrap.frame || wrap.carry || word(shape, 6) != 5)
        return EXIT_FAILURE;
    if (xtr_tick_course_shape(shape).action != XTR_SHAPE_WAIT || word(shape, 6) != 4)
        return EXIT_FAILURE;
    store(shape, 6, 0);
    const XtrShapeTick wait = xtr_tick_course_shape(shape);
    if (wait.action != XTR_SHAPE_WAIT || !wait.carry || word(shape, 6) != 0xffff)
        return EXIT_FAILURE;
    store(shape, 6, 1);
    const XtrShapeTick advance = xtr_tick_course_shape(shape);
    if (advance.action != XTR_SHAPE_ADVANCE || advance.frame != 1 || word(shape, 6) != 5)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
