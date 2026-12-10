#include "race_display_config.h"
#include "race_display_scratch.h"
#include "race_driver_notice.h"
#include "race_match_control.h"
#include "race_present.h"
#include "race_projection.h"
#include "race_ram.h"
#include "race_setup.h"

#include <string.h>

enum {
    SHORT_PROFILES = 0x8df8a8, WIDE_PROFILES = 0x8df6e8, HEIGHT_PRESETS = 0x8df34c,
    PROFILE_CHOICES = 0x8dfa68, PROFILE_BYTES = 14, ACTIVE_PROFILE = 0x8df6e4,
    LOCAL_VIEWS = 0x8e141c, WIDE_AVAILABLE = 0x8e144c, DRAW_PROFILE = 0x8e143e, EXTRA_VIEW = 0x8e1ecc,
    DRAW_WIDTH = 0x8e1428, DRAW_HEIGHT = 0x8e142a, DRAW_DENSE = 0x8e1430, DRAW_TALL = 0x8e1432,
    CAMERA_HEIGHT = 0x8e1436, HORIZON = 0x8e1438, VIEW_DIRTY = 0x8e1476, PROJECTION = 0x8e4170,
    ALL_BANKS = 0x902224, DRAW_BANKS = 0x902230, SPARE_BANKS = 0x90223c, DRAW_SLOT_2 = 0x902238,
    SPRITE_WORKSPACE = 0x8e1450, RASTER_WORKSPACE = 0x90224c, DISPLAY_TOKEN = 0xdff000,
    ROSTER = 0x8e16da, CAR_STRIDE = 0xe2, CAR_COUNT = 0x8e1422, EXTRA_CAR = 0x8e1dea,
    NOTICE_TABLE = 0x90f9a8, START_PHASE = 0x90ecc4, PAUSE_STATE = 0x8e151c,
};

static void write_byte_addresses(XtrEffectMemory m, const uint32_t *addresses, size_t count, uint16_t value)
{
    for (size_t i = 0; i < count; ++i) xtr_ram_write8(m, addresses[i], (uint8_t)value);
}

XtrEffectFault xtr_display_choose_profile(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t local = xtr_ram_read16(m, LOCAL_VIEWS);
    const bool extra = xtr_ram_read16(m, EXTRA_VIEW) != 0;
    const unsigned layout = local - (extra ? 0u : 1u);
    if (layout >= XTR_VIEW_LAYOUTS) return (XtrEffectFault){"invalid XTR viewport layout", LOCAL_VIEWS};
    const uint32_t selector = PROFILE_CHOICES + 2u * layout;
    const unsigned preset = xtr_ram_read16(m, selector);
    if (preset >= XTR_VIEW_PROFILES) return (XtrEffectFault){"invalid XTR viewport preset", selector};
    const uint32_t bank = (xtr_ram_read16(m, DRAW_PROFILE) & 0x8000u) ? WIDE_PROFILES : SHORT_PROFILES;
    const uint32_t row = bank + layout * XTR_VIEW_PROFILES * PROFILE_BYTES;
    XtrViewProfile profiles[XTR_VIEW_PROFILES];
    uint16_t heights[XTR_VIEW_PROFILES];
    for (unsigned i = 0; i < XTR_VIEW_PROFILES; ++i) {
        const uint32_t p = row + PROFILE_BYTES * i;
        profiles[i] = (XtrViewProfile){
            xtr_ram_read16(m, p), xtr_ram_read16(m, p + 2), xtr_ram_read16(m, p + 4),
            xtr_ram_read16(m, p + 6), xtr_ram_read16(m, p + 8), xtr_ram_read16(m, p + 10), xtr_ram_read16(m, p + 12),
        };
        heights[i] = xtr_ram_read16(m, HEIGHT_PRESETS + 2u * i);
    }
    const XtrRaceViewport view = xtr_race_viewport(profiles, heights, preset, local, extra,
                                                   xtr_ram_read16(m, WIDE_AVAILABLE) != 0);
    const uint32_t profile = row + PROFILE_BYTES * view.preset;
    if (view.reset_preset) {
        xtr_ram_write16(m, selector, (uint16_t)view.preset);
        xtr_ram_write16(m, row + PROFILE_BYTES * preset + 10, 2);
        xtr_ram_write16(m, profile + 10, view.profile.vertical_step);
    }
    xtr_ram_write32(m, ACTIVE_PROFILE, profile);
    xtr_ram_write16(m, 0x8e1424, view.profile.horizontal_step);
    xtr_ram_write16(m, 0x8e1426, view.profile.vertical_step);
    xtr_ram_write16(m, DRAW_WIDTH, view.width);
    xtr_ram_write16(m, DRAW_HEIGHT, view.height);
    xtr_ram_write16(m, 0x8e142c, view.buffer_height);
    xtr_ram_write16(m, 0x8e142e, view.total_height);
    xtr_ram_write16(m, DRAW_DENSE, view.double_width);
    xtr_ram_write16(m, DRAW_TALL, view.double_height);
    xtr_ram_write16(m, 0x8e1434, view.quarter_width);
    xtr_ram_write16(m, CAMERA_HEIGHT, view.profile.camera_height);
    xtr_ram_write16(m, HORIZON, view.horizon);
    xtr_ram_write16(m, 0x8e143a, view.profile.panorama);
    xtr_ram_write16(m, 0x8e14b4, view.profile.frame_cap);

    /* Authored status-strip and display geometry, in ordinary data memory. */
    for (unsigned i = 0; i < 8; ++i) xtr_ram_write8(m, 0x91b6a0 + i * 16u, (uint8_t)view.display_top);
    xtr_ram_write16(m, 0x91b720, view.status_origin);
    const uint32_t insets[] = {0x91b6a1, 0x91b6b1};
    write_byte_addresses(m, insets, sizeof insets / sizeof *insets, view.left_inset);
    xtr_ram_write8(m, 0x91b6c1, (uint8_t)view.right_inset);
    xtr_ram_write16(m, 0x91f77c, view.display_control);
    xtr_ram_write16(m, 0x91f790, view.row_modulo);
    xtr_ram_write8(m, 0x91f798, (uint8_t)view.display_top);
    xtr_ram_write8(m, 0x91f799, (uint8_t)view.display_left);
    xtr_ram_write8(m, 0x91f79c, (uint8_t)view.display_bottom);
    xtr_ram_write8(m, 0x91f79d, (uint8_t)view.display_right);
    xtr_ram_write8(m, 0x91f7a1, (uint8_t)view.window_left);
    xtr_ram_write8(m, 0x91f7a5, (uint8_t)view.window_right);
    const uint32_t window[] = {0x91f7a6, 0x91f7f6, 0x91fa72};
    write_byte_addresses(m, window, sizeof window / sizeof *window, view.window_bottom);
    xtr_ram_write8(m, 0x91f818, (uint8_t)view.strip_top);
    xtr_ram_write8(m, 0x91f81c, (uint8_t)view.strip_bottom);

    f->a[0] = profile;
    f->a[1] = row;
    f->a[3] = HEIGHT_PRESETS;
    xtr_callback_word(&f->d[0], view.double_width ? view.width : view.strip_bottom);
    f->d[1] = view.display_rows;
    xtr_callback_word(&f->d[2], view.right_inset);
    xtr_callback_word(&f->d[3], view.height);
    f->x = view.double_width ? (view.profile.width & 0x8000u) != 0 : view.strip_bottom < view.strip_top;
    xtr_callback_test(f, 16, view.double_width ? view.width : 0);
    return (XtrEffectFault){0};
}

static XtrRaceBufferLayout buffer_layout(XtrEffectMemory m)
{
    return xtr_race_buffer_layout(xtr_ram_read16(m, WIDE_AVAILABLE) != 0,
                                  (xtr_ram_read16(m, DRAW_PROFILE) & 0x8000u) != 0);
}

void xtr_display_swap_banks(XtrCallbackState *f, XtrEffectMemory m)
{
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t offset = 4u * i;
        const uint32_t active = xtr_ram_read32(m, DRAW_BANKS + offset);
        xtr_ram_write32(m, DRAW_BANKS + offset, xtr_ram_read32(m, SPARE_BANKS + offset));
        xtr_ram_write32(m, SPARE_BANKS + offset, active);
        f->d[i] = active;
    }
    xtr_callback_test(f, 32, xtr_ram_read32(m, DRAW_SLOT_2));
}

void xtr_display_allocate_banks(XtrCallbackState *f, const XtrDisplayConfig *c)
{
    const XtrEffectMemory m = c->memory;
    const XtrRaceBufferLayout layout = buffer_layout(m);
    for (unsigned i = 0; i < layout.count; ++i) {
        const uint32_t base = c->allocate(m.context, layout.allocate[i].bytes, layout.allocate[i].fast);
        xtr_ram_write32(m, ALL_BANKS + 4u * layout.allocate[i].slot, base + layout.allocate[i].prefix);
    }
    f->x = 0;
    if (layout.swap_draw_banks) xtr_display_swap_banks(f, m);
    else if (xtr_ram_read16(m, WIDE_AVAILABLE)) xtr_callback_test(f, 16, xtr_ram_read16(m, DRAW_PROFILE));
    else xtr_callback_test(f, 32, xtr_ram_read32(m, DRAW_SLOT_2));
}

void xtr_display_create_workspace(XtrCallbackState *f, const XtrDisplayConfig *c)
{
    const XtrEffectMemory m = c->memory;
    xtr_ram_write32(m, SPRITE_WORKSPACE, c->allocate(m.context, 0x1f40, false));
    xtr_ram_write32(m, RASTER_WORKSPACE, c->allocate(m.context, 0x8110, false));
    xtr_display_allocate_banks(f, c);
    static const uint16_t counters[] = {0, 0, 0, 1, 0, 1};
    for (unsigned i = 0; i < sizeof counters / sizeof *counters; ++i)
        xtr_ram_write16(m, 0x8e14a8 + 2u * i, counters[i]);
    xtr_callback_test(f, 16, 1);
}

void xtr_display_clear_banks(XtrCallbackState *f, XtrEffectMemory m)
{
    static const unsigned slots[] = {0, 1, 2, 9, 3, 4, 5};
    const XtrRaceBufferLayout layout = buffer_layout(m);
    for (unsigned i = 0; i < sizeof slots / sizeof *slots; ++i) {
        const uint32_t bytes = layout.clear_bytes[slots[i]];
        if (!bytes) continue;
        const uint32_t start = xtr_ram_read32(m, ALL_BANKS + 4u * slots[i]);
        memset(m.memory(m.context, start, bytes), 0, bytes);
        f->a[0] = start + bytes;
    }
    f->d[7] = 0xffffu;
    xtr_callback_test(f, 32, 0);
}

XtrEffectFault xtr_display_build_scratch(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrDisplayScratch out;
    if (!xtr_build_display_scratch(m, f->a[2], f->a[3], &out))
        return (XtrEffectFault){"invalid XTR display workspace layout", XTR_DISPLAY_BUILD_SCRATCH};
    f->a[0] = out.tail_source;
    f->a[1] = out.tail_end;
    f->a[2] = out.sprite_buffer;
    f->d[0] = (f->a[3] & 0xffff0000u) | out.rows;
    f->d[1] = out.plane_span;
    f->d[2] = out.top;
    f->d[3] = out.rows;
    f->d[7] = 0xffffu;
    f->x = out.extend;
    xtr_callback_test(f, 32, out.last_word);
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_display_fill_gradient(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrGradientScratch out;
    if (!xtr_fill_gradient_scratch(m, &out))
        return (XtrEffectFault){"invalid XTR gradient workspace layout", XTR_DISPLAY_FILL_GRADIENT};
    f->a[0] = out.end;
    f->a[1] = out.sky_end;
    f->a[2] = out.ground_end;
    f->d[0] = out.last_red_high;
    f->d[1] = out.last_red_low;
    f->d[2] = out.last_color_low;
    f->d[5] = out.stride;
    if (out.long_counter) f->d[6] = out.row_counter;
    else xtr_callback_word(&f->d[6], (uint16_t)out.row_counter);
    f->d[7] |= 0xffffu;
    f->x = 0;
    xtr_callback_test(f, 32, out.flag_value);
    return (XtrEffectFault){0};
}

static void reset_car_draw(XtrEffectMemory m, uint32_t car)
{
    xtr_ram_write16(m, car + 0x9e, 0xfff5);
    xtr_ram_write16(m, car + 0x2e, 0xff38);
    xtr_ram_write16(m, car + 0xa4, UINT16_MAX);
    xtr_ram_write16(m, car + 0xac, UINT16_MAX);
}

XtrEffectFault xtr_display_bind_raster(XtrCallbackState *f, const XtrDisplayConfig *c)
{
    const XtrEffectMemory m = c->memory;
    xtr_ram_write16(m, 0x8e14a6, 1);
    xtr_ram_write16(m, 0x902340, 2);
    xtr_ram_write16(m, 0x902342, 2);
    xtr_ram_write32(m, 0x902344, xtr_ram_read32(m, DRAW_SLOT_2));
    xtr_ram_write16(m, 0x8e145c, UINT16_MAX);
    xtr_ram_write16(m, 0x8e145e, UINT16_MAX);
    f->a[2] = xtr_ram_read32(m, SPRITE_WORKSPACE);
    f->a[3] = xtr_ram_read32(m, ALL_BANKS);
    const XtrEffectFault scratch = xtr_display_build_scratch(f, m);
    if (scratch.reason) return scratch;

    static const uint32_t destinations[] = {
        0x910892, 0x91088e, 0x91089a, 0x910896, 0x91089e, 0x911a7a, 0x8e1440, 0x8e1444, 0x8e1460, 0x8e1448,
    };
    if (xtr_ram_read16(m, DRAW_PROFILE) & 0x8000u) {
        const uint32_t profile = xtr_ram_read32(m, 0x8dfa80) + (xtr_ram_read16(m, DRAW_DENSE) ? 0u : 0x28u);
        for (unsigned i = 0; i < sizeof destinations / sizeof *destinations; ++i)
            xtr_ram_write32(m, destinations[i], xtr_ram_read32(m, profile + 4u * i));
        f->a[0] = profile;
    } else {
        static const uint32_t alternate[] = {
            0x9101c6, 0x910556, 0x9108d8, 0x910c9e, 0x8dfb84, 0x8e0384, 0, 0x91ce7c, 4, 0x8dfb24,
        };
        for (unsigned i = 0; i < sizeof alternate / sizeof *alternate; ++i)
            if (alternate[i]) xtr_ram_write32(m, destinations[i], alternate[i]);
    }
    const XtrViewportStorage sizes = xtr_viewport_storage(xtr_ram_read16(m, DRAW_WIDTH), xtr_ram_read16(m, DRAW_HEIGHT));
    xtr_ram_write32(m, 0x8e1514, sizes.chunky_bytes);
    xtr_ram_write32(m, 0x8e1518, sizes.legacy_bytes);
    const XtrRacePresentResult palette = xtr_race_present_palette(c->storage, c->palette);
    if (palette.error) return (XtrEffectFault){palette.error, palette.address};

    const uint16_t count = xtr_ram_read16(m, CAR_COUNT);
    if (!count || count > 8) return (XtrEffectFault){"invalid XTR car count for raster setup", CAR_COUNT};
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t car = ROSTER + CAR_STRIDE * i;
        reset_car_draw(m, car);
        xtr_ram_write32(m, car + 0xd8, UINT32_MAX);
        xtr_ram_write32(m, car + 0xdc, UINT32_MAX);
    }
    reset_car_draw(m, EXTRA_CAR);
    xtr_ram_write16(m, VIEW_DIRTY, 1);
    f->d[0] = sizes.chunky_bytes;
    f->d[1] = sizes.legacy_bytes;
    xtr_callback_word(&f->d[2], sizes.legacy_row_bytes);
    f->d[7] |= 0xffffu;
    f->a[3] = EXTRA_CAR;
    f->a[6] = DISPLAY_TOKEN;
    f->x = 0;
    xtr_callback_test(f, 16, 1);
    return (XtrEffectFault){0};
}

void xtr_display_reset_dirty_rows(XtrEffectMemory m, uint16_t last_row)
{
    /* The chunky banks reserve a four-byte dirty record per viewport.
     * Reset the whole active prefix when the height changes. Otherwise
     * a third or fourth panel can inherit an extent from the old layout. */
    const unsigned views = xtr_ram_read16(m, LOCAL_VIEWS) + (xtr_ram_read16(m, EXTRA_VIEW) != 0);
    const unsigned prefix = views <= 2 ? 8 : views == 3 ? 12 : 16;
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t bank = xtr_ram_read32(m, DRAW_BANKS + 4u * i);
        for (unsigned offset = 2; offset <= prefix; offset += 2)
            xtr_ram_write16(m, bank - offset, last_row);
    }
}

XtrEffectFault xtr_display_build_projection(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t horizon = xtr_ram_read16(m, HORIZON), width = xtr_ram_read16(m, DRAW_WIDTH);
    XtrHorizonProjection projection;
    XtrProjectionRow rows[XTR_PROJECTION_MAX_HORIZON];
    if (!xtr_rebuild_road_projection(xtr_ram_read16(m, CAMERA_HEIGHT), horizon, xtr_ram_read16(m, DRAW_TALL) != 0,
                                     width, xtr_ram_read16(m, DRAW_HEIGHT), rows, &projection))
        return (XtrEffectFault){"invalid XTR road projection dimensions", XTR_DISPLAY_BUILD_PROJECTION};
    for (unsigned i = 0; i < horizon - 1u; ++i) {
        xtr_ram_write32(m, PROJECTION + 8u * i, rows[i].distance);
        xtr_ram_write32(m, PROJECTION + 8u * i + 4, rows[i].reciprocal);
    }
    xtr_ram_write32(m, PROJECTION + 8u * (horizon - 1u), XTR_PROJECTION_END);
    xtr_ram_write16(m, 0x8e14da, projection.road_rows);
    xtr_ram_write16(m, 0x8e14dc, projection.sky_rows);
    xtr_ram_write32(m, 0x8e14de, projection.cutoff_offset);
    xtr_display_reset_dirty_rows(m, projection.last_row);
    for (unsigned i = 0; i < 3; ++i)
        f->a[i] = xtr_ram_read32(m, DRAW_BANKS + 4u * i) - 8u;
    const uint32_t cutoff = projection.road_rows == horizon - 1u ? XTR_PROJECTION_END : rows[projection.road_rows].distance;
    f->a[3] = PROJECTION + (projection.road_rows + 1u) * 8u;
    f->d[0] = projection.road_rows;
    f->d[1] = (cutoff & 0xffff0000u) | projection.last_row;
    f->d[2] = width;
    f->d[3] = projection.cutoff_offset;
    f->d[4] = rows[horizon - 2u].distance;
    f->d[7] |= 0xffffu;
    f->x = 0;
    xtr_callback_test(f, 16, projection.last_row);
    return (XtrEffectFault){0};
}

static XtrEffectFault configure_draw(XtrCallbackState *f, const XtrDisplayConfig *c)
{
    XtrEffectFault fault = xtr_display_bind_raster(f, c);
    if (!fault.reason) fault = xtr_display_build_projection(f, c->memory);
    if (!fault.reason) fault = xtr_display_fill_gradient(f, c->memory);
    return fault;
}

XtrEffectFault xtr_display_prepare(XtrCallbackState *f, const XtrDisplayConfig *c)
{
    const XtrEffectFault fault = xtr_display_choose_profile(f, c->memory);
    if (fault.reason) return fault;
    xtr_display_create_workspace(f, c);
    return configure_draw(f, c);
}

XtrEffectFault xtr_display_config_action(XtrCallbackState *f, const XtrDisplayConfig *c, uint32_t entry)
{
    const XtrEffectMemory m = c->memory;
    switch (entry) {
    case XTR_DISPLAY_CHOOSE_PROFILE: return xtr_display_choose_profile(f, m);
    case XTR_DISPLAY_CREATE_WORKSPACE: xtr_display_create_workspace(f, c); break;
    case XTR_DISPLAY_ALLOCATE_BANKS: xtr_display_allocate_banks(f, c); break;
    case XTR_DISPLAY_CLEAR_BANKS: xtr_display_clear_banks(f, m); break;
    case XTR_DISPLAY_BIND_RASTER: return xtr_display_bind_raster(f, c);
    case XTR_DISPLAY_BUILD_SCRATCH: return xtr_display_build_scratch(f, m);
    case XTR_DISPLAY_FILL_GRADIENT: return xtr_display_fill_gradient(f, m);
    case XTR_DISPLAY_SWAP_BANKS: xtr_display_swap_banks(f, m); break;
    case XTR_DISPLAY_BUILD_PROJECTION: return xtr_display_build_projection(f, m);
    default: return (XtrEffectFault){"invalid XTR display setup entry", entry};
    }
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_display_refresh(XtrCallbackState *f, const XtrDisplayConfig *c)
{
    const XtrEffectMemory m = c->memory;
    XtrEffectFault fault = xtr_display_choose_profile(f, m);
    if (fault.reason) return fault;
    xtr_display_clear_banks(f, m);
    fault = configure_draw(f, c);
    if (!fault.reason) fault = xtr_effect_tick_palette(f, m, c->palette);
    if (fault.reason) return fault;

    xtr_ram_write16(m, 0x8e1538, 0);
    xtr_callback_test(f, 16, 0);
    f->a[0] = NOTICE_TABLE;
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned d = 4; d < 8; ++d) {
            f->d[d] = xtr_ram_word_index(xtr_ram_read16(m, f->a[0]));
            f->a[0] += 2;
        }
        const uint16_t kind = (uint16_t)f->d[4];
        xtr_callback_test(f, 16, kind);
        if (!xtr_publish_driver_notice(m, (uint16_t)f->d[7], kind, (uint16_t)f->d[5], (uint16_t)f->d[6]))
            return (XtrEffectFault){"invalid XTR viewport notice slot", f->a[0] - 8u};
    }
    const uint16_t phase = xtr_ram_read16(m, START_PHASE);
    xtr_callback_compare(f, 16, phase, 5);
    if (!f->z) {
        xtr_callback_compare(f, 16, phase, 0xfffeu);
        if ((phase ^ 0x8000u) > (0xfffeu ^ 0x8000u)) {
            const uint16_t signal = xtr_ram_read16(m, 0x90d8c2);
            xtr_callback_word(&f->d[0], signal);
            xtr_callback_test(f, 16, signal);
            f->pc = XTR_MATCH_SHOW_SIGNAL;
            if (!xtr_match_start_signal(f, m))
                return (XtrEffectFault){"invalid refreshed XTR countdown signal", f->pc};
        }
    }
    const uint16_t pause = xtr_ram_read16(m, PAUSE_STATE);
    xtr_callback_compare(f, 16, pause, 1);
    if (pause == 1) {
        xtr_ram_write16(m, 0x90cef6, 0);
        xtr_callback_test(f, 16, 0);
    }
    const uint32_t previous_display = xtr_ram_read32(m, 0x8e146a);
    xtr_ram_write32(m, 0x8dce92, previous_display);
    xtr_callback_test(f, 32, previous_display);
    f->pc = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
    return (XtrEffectFault){0};
}
