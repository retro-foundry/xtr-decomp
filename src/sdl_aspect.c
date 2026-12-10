#include "sdl_aspect.h"
#include "chunky_frame.h"
#include "race_canvas.h"

#include <string.h>

static uint32_t component(const char **text)
{
    uint32_t n = 0;
    while (**text >= '0' && **text <= '9') {
        const uint32_t digit = (uint32_t)(**text - '0');
        if (n > (UINT32_MAX - digit) / 10u) return 0;
        n = n * 10u + digit;
        ++*text;
    }
    return n;
}

bool xtr_aspect_parse(const char *text, XtrAspect *out)
{
    if (!strcmp(text, "original")) {
        *out = (XtrAspect){XTR_ASPECT_ORIGINAL, 0, 0};
        return true;
    }
    if (!strcmp(text, "auto")) {
        *out = (XtrAspect){XTR_ASPECT_AUTO, 0, 0};
        return true;
    }
    const uint32_t width = component(&text);
    if (!width || *text++ != ':') return false;
    const uint32_t height = component(&text);
    if (!height || *text) return false;
    *out = (XtrAspect){XTR_ASPECT_FIXED, width, height};
    return true;
}

unsigned xtr_aspect_columns(XtrAspect aspect, int output_width, int output_height)
{
    if (aspect.mode == XTR_ASPECT_ORIGINAL || output_width <= 0 || output_height <= 0)
        return XTR_CHUNKY_WIDTH;
    const uint64_t w = aspect.mode == XTR_ASPECT_FIXED ? aspect.width : (uint32_t)output_width;
    const uint64_t h = aspect.mode == XTR_ASPECT_FIXED ? aspect.height : (uint32_t)output_height;
    if (!h || w * XTR_CHUNKY_HEIGHT > h * XTR_RACE_MAX_COLUMNS) return 0;
    /* Multiples of four keep centre rays aligned in both 1x and 2x panels.
       The rounded raster width does not define the output rectangle. */
    const unsigned columns = (unsigned)(4u * ((w * XTR_CHUNKY_HEIGHT + 2u * h) / (4u * h)));
    return columns < XTR_CHUNKY_WIDTH ? XTR_CHUNKY_WIDTH : columns;
}

XtrDisplayRect xtr_aspect_fit(XtrAspect aspect, int output_width, int output_height)
{
    if (aspect.mode != XTR_ASPECT_FIXED || !aspect.width || !aspect.height)
        return (XtrDisplayRect){0, 0, output_width, output_height};
    if (output_width <= 0 || output_height <= 0) return (XtrDisplayRect){0};
    const uint64_t scaled_w = (uint64_t)output_height * aspect.width;
    const uint64_t scaled_h = (uint64_t)output_width * aspect.height;
    const int w = scaled_w < scaled_h ? (int)((scaled_w + aspect.height / 2u) / aspect.height) : output_width;
    const int h = scaled_h < scaled_w ? (int)((scaled_h + aspect.width / 2u) / aspect.width) : output_height;
    return (XtrDisplayRect){(output_width - w) / 2, (output_height - h) / 2, w ? w : 1, h ? h : 1};
}
