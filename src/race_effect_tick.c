#include "race_effect_tick.h"
#include "race_object_motion.h"
#include "race_palette.h"
#include "race_ram.h"
#include "race_weapon_step.h"

enum {
    ACTIVE_COURSE = 0x8e1fa2, COURSE_PROTOTYPES_LAST = 0x902348, COURSE_PROTOTYPES = 0x90234a,
    COURSE_SHAPES = 0x90234e, RACE_FIELD = 0x8e14b6, RACE_MODE = 0x8e1540, FIELD_MASK = 0x8e14c4,
    GAMEPLAY_SEED = 0x91cd88, SHARED_CUE = 0x9202b0, DUST_BANKS = 0x902372,
    TRANSIENT_LAST = 0x904482, TRANSIENT_LIST = 0x904484, TRANSIENT_OBJECT_LAST = 0x9047e6,
    PROJECTILE_LAST = 0x903558, PROJECTILE_LIST = 0x90355a, PROJECTILE_TABLE = 0x918928,
    PROJECTILE_STEP_END = 0x91891a, HANDLING_TABLE = 0x8e1592, WAYPOINTS = 0x8e1fbe, WAYPOINT_LAST = 0x8e1f9e,
};

static uint8_t *span(XtrEffectMemory m, uint32_t address, uint32_t bytes)
{
    return m.memory(m.context, address, bytes);
}

XtrEffectFault xtr_effect_tick_palette(XtrCallbackState *f, XtrEffectMemory m, uint32_t *palette)
{
    const uint32_t course = xtr_ram_read32(m, ACTIVE_COURSE);
    const uint16_t count = xtr_ram_read16(m, course + 0xa4);
    if (count > 8) return (XtrEffectFault){"invalid XTR course palette range count", course + 0xa4};
    if (count) {
        const uint32_t source = xtr_ram_read32(m, course + 0x78) + 4u * XTR_COURSE_PALETTE_FIRST;
        const uint8_t *authored = span(m, source, XTR_COURSE_PALETTE_SIZE * 4);
        for (unsigned i = 0; i < count; ++i) {
            const uint32_t range = xtr_ram_read32(m, course + 0x84 + 4u * i);
            const uint32_t size = xtr_ram_read32(m, course + 0x17a + 4u * i);
            if (xtr_course_palette_tick(span(m, range, size), size, authored,
                                        palette + XTR_COURSE_PALETTE_FIRST) == XTR_PALETTE_INVALID)
                return (XtrEffectFault){"invalid XTR course palette animation range", range};
        }
    }
    f->a[6] = 0xdff000; /* Original display token for the next stage. */
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_effect_tick_course_objects(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t last = xtr_ram_read16(m, COURSE_PROTOTYPES_LAST);
    xtr_callback_word(&f->d[7], last);
    if (last & 0x8000u) return (XtrEffectFault){0};
    if (last >= 6) return (XtrEffectFault){"invalid XTR course prototype count", COURSE_PROTOTYPES_LAST};
    const uint32_t objects = xtr_ram_read32(m, COURSE_PROTOTYPES);
    for (unsigned i = 0; i <= last; ++i) {
        const uint32_t at = objects + XTR_COURSE_PROTOTYPE_BYTES * i;
        const XtrPrototypeTick tick = xtr_tick_course_prototype(span(m, at, XTR_COURSE_PROTOTYPE_BYTES), f->x);
        if (tick.height_register_reset) f->d[0] = tick.height;
        else xtr_callback_word(&f->d[0], tick.height);
        if (tick.secondary_written) xtr_callback_word(&f->d[1], tick.secondary_word);
        f->x = tick.carry;
    }
    f->a[0] = xtr_ram_read32(m, COURSE_SHAPES);
    for (unsigned i = 0; i < 6; ++i) {
        xtr_callback_word(&f->d[7], (uint16_t)(5u - i));
        const uint32_t shape = f->a[1] = xtr_ram_read32(m, f->a[0]);
        f->a[0] += 4;
        if (!shape) return (XtrEffectFault){0};
        const XtrShapeTick tick = xtr_tick_course_shape(span(m, shape, XTR_COURSE_SHAPE_HEADER_BYTES));
        if (tick.action == XTR_SHAPE_WRAP) f->d[0] = tick.frame;
        else if (tick.action != XTR_SHAPE_WAIT) xtr_callback_word(&f->d[0], tick.frame);
        f->x = tick.carry;
    }
    f->d[7] |= 0xffffu;
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_effect_tick_transients(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t active = xtr_ram_read16(m, TRANSIENT_LAST);
    if (active & 0x8000u) return (XtrEffectFault){0};
    XtrTransientState state = {.active_last = active, .object_last = xtr_ram_read16(m, TRANSIENT_OBJECT_LAST)};
    if (!xtr_tick_transient_effects(m, &state, span(m, TRANSIENT_LIST, XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES)))
        return (XtrEffectFault){"invalid XTR transient sprite list", TRANSIENT_LIST};
    xtr_ram_write16(m, TRANSIENT_LAST, state.active_last);
    xtr_ram_write16(m, TRANSIENT_OBJECT_LAST, state.object_last);
    f->a[0] = m.vectors;
    f->a[1] = TRANSIENT_LIST + XTR_TRANSIENT_BYTES * state.visited;
    f->a[5] = state.last_object;
    xtr_callback_word(&f->d[5], state.last_kind);
    f->d[6] |= 0xffffu;
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_effect_tick_dust(XtrCallbackState *f, XtrEffectMemory m)
{
    if (!xtr_tick_race_dust(span(m, DUST_BANKS, XTR_DUST_CARS * XTR_DUST_BANK_BYTES),
                            xtr_ram_read32(m, RACE_FIELD), xtr_ram_read16(m, FIELD_MASK)))
        return (XtrEffectFault){"invalid XTR wheel and surface particle list", DUST_BANKS};
    if (!xtr_ram_read16(m, RACE_MODE)) {
        static const uint32_t shape_aliases[] = {0x905370, 0x905394};
        for (unsigned i = 0; i < sizeof shape_aliases / sizeof *shape_aliases; ++i) {
            const uint32_t shape = xtr_ram_read32(m, shape_aliases[i]);
            xtr_tick_course_shape(span(m, shape, XTR_COURSE_SHAPE_HEADER_BYTES));
        }
    }
    f->pc = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_effect_expire_projectile(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t previous = xtr_ram_read16(m, PROJECTILE_LAST);
    f->a[1] = xtr_retire_projectile(span(m, f->a[2], XTR_PROJECTILE_BYTES), span(m, PROJECTILE_LAST, 2));
    xtr_callback_sum(f, 16, previous, 1, true);
    if (!xtr_projectile_spawn(f, m, XTR_PROJECTILE_BURST))
        return (XtrEffectFault){"invalid XTR projectile burst list", f->a[2]};
    f->pc = PROJECTILE_STEP_END;
    return (XtrEffectFault){0};
}

static XtrEffectFault finish_motion(XtrCallbackState *f, XtrEffectMemory m, XtrProjectileMove move)
{
    f->a[0] = m.vectors;
    if (!move.on_course) return xtr_effect_expire_projectile(f, m);
    f->a[1] = xtr_ram_read32(m, f->a[2] + 2);
    f->d[0] = (move.x << 16) | (move.x >> 17);
    f->d[1] = (move.z << 16) | (move.z >> 17);
    f->x = (move.z & 0x10000u) != 0;
    xtr_callback_test(f, 16, f->d[1]);
    return (XtrEffectFault){0};
}

static XtrEffectFault step_projectile(XtrCallbackState *f, XtrEffectMemory m, uint8_t *slot, uint16_t kind)
{
    const XtrProjectileClock clock = xtr_tick_projectile_clock(slot);
    xtr_callback_sum(f, 16, clock.previous_life, 1, true);
    if (clock.expired) return xtr_effect_expire_projectile(f, m);

    /* The authored motion table aliases multiple items to a single action. */
    const uint32_t entry = xtr_ram_read32(m, PROJECTILE_TABLE + 4u * xtr_ram_word_index(kind));
    switch (entry) {
    case 0x918468: case 0x9186b8: {
        const XtrProjectileMove move = xtr_move_straight_projectile(m, slot, entry == 0x918468 ? 122 : 125);
        xtr_callback_word(&f->d[5], move.heading);
        return finish_motion(f, m, move);
    }
    case 0x9184b6: {
        f->a[4] = xtr_ram_read32(m, f->a[2] + 0x0c);
        const XtrProjectileMove move = xtr_tick_homing_projectile(m, slot, xtr_ram_read16(m, RACE_MODE));
        xtr_callback_word(&f->d[3], move.heading);
        return finish_motion(f, m, move);
    }
    case 0x9185f6: case 0x91860a:
        if (entry == 0x9185f6) xtr_roll_waypoint_cue(span(m, GAMEPLAY_SEED, 4), span(m, SHARED_CUE, 1));
        xtr_tick_waypoint_projectile(m, slot, xtr_ram_read32(m, WAYPOINTS), xtr_ram_read16(m, WAYPOINT_LAST));
        break;
    case 0x918706:
        xtr_flash_projectile(m, slot, xtr_ram_read16(m, FIELD_MASK), 0x9076b4, 0x9077d6);
        break;
    case 0x918734: case 0x91876e: case 0x9187a8:
        f->a[4] = xtr_ram_read32(m, f->a[2] + 0x1e);
        xtr_tick_car_effect(m, slot, span(m, PROJECTILE_LAST, 2), HANDLING_TABLE, entry != 0x9187a8);
        break;
    case 0x9187d0: case 0x918844: {
        const bool moving = entry == 0x918844;
        const XtrProjectileArc arc = xtr_tick_ballistic_projectile(m, slot, span(m, PROJECTILE_LAST, 2), moving);
        xtr_callback_word(&f->d[5], arc.move.heading);
        const XtrEffectFault fault = finish_motion(f, m, arc.move);
        if (fault.reason) return fault;
        if (moving && arc.landed) {
            xtr_callback_word(&f->d[4], arc.height);
            if (!xtr_projectile_land(f, m)) return (XtrEffectFault){"invalid XTR projectile landing list", f->a[2]};
        }
        break;
    }
    case PROJECTILE_STEP_END: break;
    default: return (XtrEffectFault){"invalid XTR projectile kind", f->a[2]};
    }
    return (XtrEffectFault){0};
}

XtrEffectFault xtr_effect_tick_projectiles(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t active = xtr_ram_read16(m, PROJECTILE_LAST);
    xtr_callback_word(&f->d[6], active);
    xtr_callback_test(f, 16, active);
    if (!(active & 0x8000u)) {
        uint8_t *const slots = span(m, PROJECTILE_LIST, XTR_PROJECTILE_SLOTS * XTR_PROJECTILE_BYTES);
        XtrProjectileScan scan = {.remaining = active + 1u};
        for (;;) {
            const int index = xtr_next_projectile(&scan, slots);
            if (index == XTR_PROJECTILES_DONE) break;
            if (index == XTR_PROJECTILES_INVALID) return (XtrEffectFault){"invalid XTR projectile list", PROJECTILE_LIST};
            const uint32_t offset = (unsigned)index * XTR_PROJECTILE_BYTES;
            f->a[2] = PROJECTILE_LIST + offset;
            const uint16_t kind = xtr_ram_read16(m, f->a[2]);
            xtr_callback_word(&f->d[0], kind);
            xtr_callback_word(&f->d[6], (uint16_t)scan.remaining);
            const XtrEffectFault fault = step_projectile(f, m, slots + offset, kind);
            if (fault.reason) return fault;
        }
        f->d[6] |= 0xffffu;
    }
    return xtr_effect_tick_dust(f, m);
}
