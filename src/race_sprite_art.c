#include "race_sprite_art.h"
#include "track_chunks.h"

static uint8_t byte(XtrSpriteArtReader m, uint32_t at)
{
    return m.byte(m.context, at);
}

static uint16_t word(XtrSpriteArtReader m, uint32_t at)
{
    return m.word(m.context, at);
}

static uint32_t longword(XtrSpriteArtReader m, uint32_t at)
{
    return m.longword(m.context, at);
}

static uint32_t signed_word_offset(uint16_t word)
{
    return word & 0x8000u ? UINT32_C(0xffff0000) | word : word;
}

static uint8_t view_bearing(XtrSpriteArtReader m, XtrSpriteArtBanks banks, uint16_t bearing)
{
    uint16_t relative = (uint16_t)(bearing - word(m, banks.camera + 0x8c));
    if (relative & 0x8000u) relative += 720;
    return byte(m, banks.bearing_frames + signed_word_offset(relative));
}

static uint16_t angled_frame(XtrSpriteArtReader m, XtrSpriteArtBanks banks, uint16_t bearing, XtrSpritePose *pose)
{
    const uint8_t code = view_bearing(m, banks, bearing);
    pose->mirror = (code & 0x80u) != 0;
    return pose->mirror ? (uint16_t)(256u - code) : code;
}

static void choose_frame(XtrSpriteArtReader m, XtrSpriteArt *out, uint32_t bank, uint32_t descriptor)
{
    out->pose.width = word(m, descriptor);
    out->pose.height = word(m, descriptor + 2);
    out->pixels = bank + longword(m, descriptor + 4);
}

static void read_car_art(XtrSpriteArtReader m, XtrSpriteArtBanks banks, uint32_t car, XtrSpriteArt *out)
{
    const uint16_t activity = word(m, car + 0x12);
    if (activity == 19)
        return;
    const uint16_t style = word(m, car + 0x30);
    const bool focused = longword(m, banks.camera + 0x82) == car;
    uint32_t graphic;
    uint16_t frame;
    if (activity == 20) {
        graphic = banks.finish_frames;
        frame = (uint16_t)(2u * style + word(m, car + 0x14));
    } else {
        const uint16_t effect = word(m, car + 0x2c);
        if ((effect == 0xfff8u && (banks.extra_view || !focused)) ||
            (effect == 0xfffbu && banks.blink_phase))
            return;
        graphic = longword(m, banks.car_styles + 44u * style + 20u);
        uint16_t bearing = word(m, car + 0x60);
        if (focused && word(m, car + 2)) {
            const unsigned lean_gain = word(m, banks.camera + 0x4a) ? 8 : 4;
            bearing = (uint16_t)(bearing + lean_gain * word(m, banks.camera + 0x54) +
                                  word(m, banks.camera + 0x62));
        }
        frame = angled_frame(m, banks, bearing, &out->pose);
    }
    if (focused) {
        out->pose.depth = word(m, banks.camera + 0x86);
        out->pose.side = 0;
    }
    out->pose.car = true;
    out->pose.elevation = word(m, car + 0x7a);
    out->pose.scale_bias = word(m, car + 0x1e);
    choose_frame(m, out, graphic, graphic + 8u * signed_word_offset(frame));
    out->status = XTR_ART_DRAW;
}

static uint32_t course_variant_size(XtrSpriteArtReader m, uint32_t course, uint32_t art)
{
    if (!course || !art) return 0;
    for (unsigned i = 0; i < XTR_COURSE_OBJECT_SLOTS; ++i)
        if (longword(m, course + XTR_COURSE_VARIANTS + 4u * i) == art)
            return longword(m, course + XTR_COURSE_VARIANT_SIZES + 4u * i);
    return 0;
}

static bool choose_variant_frame(XtrSpriteArtReader m, XtrSpriteArt *out, uint32_t art, uint32_t bytes)
{
    /* Some OBJX assets, including data_1's caphit.obj, are ordinary
     * eight-byte shape headers and frame tables. The original break
     * callback can send them to the inline sprite reader as kind 5. */
    if (bytes < 16) return false;
    const uint16_t count = word(m, art), frame = word(m, art + 2);
    const uint32_t header = 8u + 8u * count;
    if (frame >= count || header > bytes) return false;
    const uint32_t desc = art + 8u + 8u * frame;
    const uint32_t offset = longword(m, desc + 4);
    const uint16_t width = word(m, desc), height = word(m, desc + 2);
    if (!width || !height || offset < header || offset > bytes || (uint32_t)width * height > bytes - offset)
        return false;
    choose_frame(m, out, art, desc);
    return true;
}

static void read_object_art(XtrSpriteArtReader m, XtrSpriteArtBanks banks, uint32_t object,
                            uint16_t kind, XtrSpriteArt *out)
{
    uint32_t graphic = longword(m, object + 8);
    const uint16_t subtype = kind == 0 ? word(m, object + 0xe) : 0;
    uint16_t frame = 0;
    out->pose.elevation = word(m, object + 6);
    if (kind & 0x8000u) {
        frame = (uint16_t)graphic;
        graphic = longword(m, banks.effect_library + signed_word_offset(kind) * 4u);
        choose_frame(m, out, graphic, graphic + signed_word_offset(frame) * 8u);
        out->pose.elevation >>= 7;
    } else if (!kind && !subtype) {
        if (!word(m, object + 0xc)) {
            const uint16_t base = word(m, graphic + 0x10);
            out->pose.elevation = (base & 0x8000u) ? 0 : base >> 5;
        }
        const uint16_t axis_x = word(m, graphic + 6);
        const uint16_t axis_z = axis_x ? 0 : word(m, graphic + 0xe);
        if (axis_x)
            out->pose.mirror = (view_bearing(m, banks, (axis_x & 0x8000u) ? 180 : 540) & 0x80u) != 0;
        else if (axis_z)
            out->pose.mirror = (view_bearing(m, banks, (axis_z & 0x8000u) ? 360 : 0) & 0x80u) != 0;
        graphic = longword(m, graphic + 0x1a);
        frame = word(m, graphic + 2);
        choose_frame(m, out, graphic, graphic + 8 + signed_word_offset(frame) * 8u);
    } else if (!kind && (subtype & 0x8000u)) {
        if (subtype == 0xfc18u) {
            out->pose.width = word(m, graphic);
            out->pose.height = word(m, graphic + 2);
            out->pixels = banks.external_graphics + longword(m, graphic + 4);
        } else {
            frame = (uint16_t)~subtype;
            choose_frame(m, out, graphic, graphic + 8 + signed_word_offset(frame) * 8u);
        }
    } else if (kind <= 3 || kind == 12) {
        const uint32_t state = longword(m, object + 0xc);
        frame = angled_frame(m, banks, word(m, state + 0xa), &out->pose);
        choose_frame(m, out, graphic, graphic + 8u * frame);
    } else {
        frame = kind;
        out->pose.width = word(m, graphic);
        out->pose.height = word(m, graphic + 2);
        out->pixels = graphic + 4;
        /* Keep the original inline OBJX route for its real sprites.
         * A height of zero cannot describe a drawable inline frame. */
        if (kind == 5 && !out->pose.height) {
            const uint32_t bytes = course_variant_size(m, banks.course, graphic);
            if (bytes && !choose_variant_frame(m, out, graphic, bytes)) {
                out->status = XTR_ART_INVALID_FRAME;
                return;
            }
        }
    }
    const uint16_t active = word(m, object + 2);
    if (active && !(active & 0x8000u))
        out->status = frame > 26 ? XTR_ART_INVALID_FRAME : XTR_ART_DRAW;
}

XtrSpriteArt xtr_race_sprite_art(XtrSpriteArtReader memory, XtrSpriteArtBanks banks, XtrSceneEntry entry)
{
    XtrSpriteArt out = {
        .pose = {.depth = entry.projection.depth, .side = entry.projection.side},
        .status = XTR_ART_SKIP,
    };
    const uint16_t kind = word(memory, entry.object);
    if (kind == 0xb68eu)
        read_car_art(memory, banks, entry.object, &out);
    else
        read_object_art(memory, banks, entry.object, kind, &out);
    return out;
}
