#ifndef XTR_RACE_SPRITE_H
#define XTR_RACE_SPRITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_SPRITE_OK, XTR_SPRITE_DESTINATION, XTR_SPRITE_COLUMN, XTR_SPRITE_ROW
} XtrSpriteResult;

typedef struct {
    uint16_t stride, source_width, source_height;
    uint32_t columns, rows, before_first_pixel;
    uint32_t column_phase, column_step;
    uint32_t row_phase, row_step;
    bool row_carry, mirror;
} XtrSpriteBlit;

/* The sprites are transparent, column-major chunky art. The destination
 * layout table gives the byte advance after each screen column. */
XtrSpriteResult xtr_draw_sprite(XtrSpriteBlit draw, uint8_t *destination, size_t destination_size,
                                const uint8_t *source, const uint8_t *column_steps);
XtrSpriteResult xtr_draw_sprite_rgb(XtrSpriteBlit draw, uint32_t *dest, unsigned pitch, unsigned width, unsigned height,
                                    const uint8_t *source, const uint32_t palette[256], const uint32_t *gradient);


#ifdef __cplusplus
}
#endif

#endif
