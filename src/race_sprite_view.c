#include "race_sprite_view.h"

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static uint16_t asr_word(uint16_t value, unsigned shift)
{
    const uint32_t mask = value & 0x8000u ? (0xffffu << (16 - shift)) : 0;
    return (uint16_t)((value >> shift) | mask);
}

static uint16_t divide_word(uint32_t dividend, uint16_t divisor)
{
    const uint32_t quotient = dividend / divisor;
    return (uint16_t)(quotient > UINT16_MAX ? dividend : quotient);
}

static uint16_t signed_divide_word(int32_t dividend, int32_t divisor)
{
    const int32_t quotient = dividend / divisor;
    return (uint16_t)(quotient < INT16_MIN || quotient > INT16_MAX ? dividend : quotient);
}

static uint32_t swap_halves(uint32_t value)
{
    return (value << 16) | (value >> 16);
}

static XtrSpritePlacement project_sprite(XtrSpriteView view, XtrSpritePose sprite, bool wide)
{
    XtrSpritePlacement result = {.dirty_bottom = view.dirty_bottom, .visibility = XTR_SPRITE_HIDDEN};
    const uint16_t factor = divide_word((uint32_t)sprite.depth * 64u, 85);
    const uint16_t modifier = asr_word((uint16_t)(factor - 64u), 1);
    const uint16_t scale = (uint16_t)(factor - modifier - asr_word(modifier, 2) +
                                      (sprite.car ? sprite.scale_bias : 0));
    if (!scale) {
        result.visibility = XTR_SPRITE_INVALID_PROJECTION;
        return result;
    }

    uint16_t width = divide_word((uint32_t)sprite.width * 64u, scale);
    uint16_t side = sprite.side;
    if (view.double_width) {
        width = (uint16_t)(2u * width);
        side = (uint16_t)(2u * side);
    }
    if (!width) return result;
    const int32_t depth = signed_word(sprite.depth);
    if (!depth) {
        result.visibility = XTR_SPRITE_INVALID_PROJECTION;
        return result;
    }
    const uint16_t center = signed_divide_word(64 * signed_word(side), depth);
    int32_t left = signed_word(center) - (width >> 1) + (view.width >> 1);
    if (!wide) left = signed_word((uint16_t)left);
    int32_t right = left + width - 1;
    if (!wide) right = signed_word((uint16_t)right);
    if (right < 0 || left >= view.width) return result;
    if (right >= view.width) right = view.width - 1;
    const uint32_t skip_x = left < 0 ? (uint32_t)-left : 0;
    if (skip_x) left = 0;

    const uint16_t height_last = (uint16_t)(sprite.height - 1);
    uint16_t height = divide_word((uint32_t)height_last * 64u, scale);
    uint16_t elevation = sprite.elevation;
    if (sprite.car && signed_word(elevation) < 0) elevation = 0;
    if (view.tall) {
        elevation = (uint16_t)(elevation - view.ground_height - 2u);
        height = (uint16_t)(2u * height);
    } else if (!sprite.car) {
        elevation >>= 1;
    }
    height >>= 1;
    if (!height) return result;
    elevation = (uint16_t)(elevation - view.ground_height - 2u);
    const uint16_t depth_offset = sprite.car ? 7u : 4u;
    const int32_t adjusted_depth = signed_word((uint16_t)(sprite.depth - depth_offset));
    if (!adjusted_depth) {
        result.visibility = XTR_SPRITE_INVALID_PROJECTION;
        return result;
    }
    const int32_t projected_y = 64 * signed_word(elevation);
    const int32_t vertical_numerator = sprite.car ? signed_word((uint16_t)projected_y) : projected_y;
    uint16_t top = (uint16_t)(signed_divide_word(vertical_numerator, adjusted_depth) +
                               view.vertical_origin - 1u);
    uint16_t bottom = (uint16_t)(top + height - 1);
    if (signed_word(bottom) < 0) return result;
    uint16_t skip_y = signed_word(top) < 0 ? (uint16_t)(0u - top) : 0;
    if (skip_y) top = 0;
    if (signed_word(top) >= signed_word(view.height)) return result;
    if (signed_word(bottom) >= signed_word(view.height)) bottom = (uint16_t)(view.height - 1);
    if (signed_word(bottom) > signed_word(view.dirty_bottom)) result.dirty_bottom = bottom;

    const uint32_t vertical_step = ((uint32_t)height_last << 16) / height;
    uint16_t visible_height = (uint16_t)(bottom - top);
    if (sprite.car && signed_word(sprite.elevation) < 0) {
        if (!vertical_step) {
            result.visibility = XTR_SPRITE_INVALID_PROJECTION;
            return result;
        }
        const uint16_t submerged = (uint16_t)((((uint32_t)(uint16_t)(0u - sprite.elevation) << 16) |
                                                0xffffu) / vertical_step);
        skip_y = (uint16_t)(skip_y + submerged);
        visible_height = (uint16_t)(visible_height - submerged);
        if (visible_height & 0x8000u) return result;
    }
    const uint32_t horizontal_step = ((uint32_t)sprite.width << 16) / width;
    const uint32_t row_step = swap_halves(vertical_step);
    result.x = (uint16_t)left;
    result.y = top;
    result.visibility = XTR_SPRITE_VISIBLE;
    result.blit = (XtrSpriteBlit){
        .stride = view.width, .source_width = sprite.width, .source_height = sprite.height,
        .columns = (uint32_t)(uint16_t)(right - left) + 1u, .rows = (uint32_t)visible_height + 1u,
        .column_phase = skip_x * horizontal_step, .column_step = horizontal_step,
        .row_phase = swap_halves(skip_y * vertical_step), .row_step = row_step,
        .row_carry = skip_y != 0 || ((uint16_t)row_step != 0 && row_step != 1),
        .mirror = sprite.mirror,
    };
    return result;
}

XtrSpritePlacement xtr_project_sprite(XtrSpriteView view, XtrSpritePose sprite)
{
    return project_sprite(view, sprite, false);
}

XtrSpritePlacement xtr_project_wide_sprite(XtrSpriteView view, XtrSpritePose sprite)
{
    return project_sprite(view, sprite, true);
}
