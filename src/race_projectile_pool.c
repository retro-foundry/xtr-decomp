#include "race_projectile_pool.h"

/* Race keeps the primary sprites adjacent to projectiles, and a separate
 * bank for transient sprites and their animation controllers. */
enum {
    PRIMARY_BASE = 0x9032d4, PRIMARY_LAST = 0x9047e4,
    PROJECTILE_BASE = 0x90355a, PROJECTILE_LAST = 0x903558,
    TRANSIENT_BASE = 0x903b1e, TRANSIENT_LAST = 0x9047e6, TRACK_LAST = 0x9047e8,
    CONTROLLER_BASE = 0x904484, CONTROLLER_LAST = 0x904482,
    LAUNCH_X = 0x917d82, LAUNCH_Z = 0x917d86, LAND_XZ = 0x917d8a,
    SPRITE_KIND = 0, SPRITE_X = 2, SPRITE_Z = 4, SPRITE_HEIGHT = 6,
    SPRITE_ART = 8, SPRITE_LINK = 12, SPRITE_SUBFRAME = 14,
    CAR_BODY_HEADING = 0x5a, CAR_HEADING = 0x5d, CAR_DIRECTION = 0x64, CAR_X = 0x6c, CAR_Z = 0x70, CAR_EXTENT = 0x7e,
    CAR_SLOT = 0x02, CAR_MODE = 0x04, CAR_MODE_CLOCK = 0x06, CAR_ITEM = 0x2c, CAR_ART = 0x30,
    CAR_COLLISION_MOTION = 0x3c, CAR_SPIN = 0x6a, CAR_HEIGHT = 0x78,
    CAR_CUE = 0xb4, CAR_DAMAGE_FLAGS = 0xb5, CAR_RECOVERY = 0xcc,
    SHOT_KIND = 0, SHOT_SPRITE = 2, SHOT_HEADING = 10, SHOT_X = 16, SHOT_Z = 20,
    SHOT_LIFE = 28, SHOT_OWNER = 30, SHOT_DELAY = 34,
    EFFECT_KIND = 0, EFFECT_SPRITE = 2, EFFECT_FRAME = 6, EFFECT_DELAY = 8, EFFECT_PASSES = 10,
    EFFECT_SPEED = 14, EFFECT_HEADING = 16,
};

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(uint8_t *p, uint32_t value)
{
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static uint16_t shift_signed_word(uint16_t value, unsigned bits)
{
    const int32_t signed_value = signed_word(value);
    const int32_t unit = (int32_t)(1u << bits);
    return (uint16_t)(signed_value >= 0 ? signed_value / unit : (signed_value - (unit - 1)) / unit);
}

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

bool xtr_mark_primary_sprite_boundary(XtrEffectMemory memory, bool *extend)
{
    /* $918b6e counts once for each scanned record and additionally for
     * each positive X. A negative X is an existing end marker. */
    uint16_t left = word(span(memory, PRIMARY_LAST, 2));
    for (unsigned i = 0; i <= XTR_PRIMARY_SPRITES; ++i) {
        *extend = left == UINT16_MAX;
        ++left;
        const uint32_t address = PRIMARY_BASE + i * XTR_EFFECT_OBJECT_BYTES + SPRITE_X;
        const uint16_t x = word(span(memory, address, 2));
        if (x & 0x8000u)
            return true;
        if (x) {
            *extend = left == 0;
            --left;
        }
        if (--left == UINT16_MAX) {
            if (i == XTR_PRIMARY_SPRITES) return false;
            set_word(span(memory, address + XTR_EFFECT_OBJECT_BYTES, 2), UINT16_MAX);
            return true;
        }
    }
    return false;
}

static uint32_t available_sprite(XtrEffectMemory memory, uint32_t base, unsigned capacity)
{
    for (unsigned i = 0; i < capacity; ++i) {
        const uint32_t address = base + i * XTR_EFFECT_OBJECT_BYTES;
        if (signed_word(word(span(memory, address + SPRITE_X, 2))) <= 0)
            return address;
    }
    return 0;
}

bool xtr_launch_projectile_sprite(XtrEffectMemory memory, uint32_t car, bool forward, XtrProjectileLaunch *launch)
{
    /* $917c66 starts behind the car at five times its authored extent.
     * $917cf6 uses four times the extent and the opposite displacement. */
    uint8_t *last = span(memory, PRIMARY_LAST, 2);
    const uint16_t previous = word(last);
    *launch = (XtrProjectileLaunch){.sprite = PRIMARY_BASE, .previous_last = previous};
    if (!(previous & 0x8000u)) {
        if (previous >= XTR_PRIMARY_SPRITES)
            return false;
        if (previous == XTR_PRIMARY_SPRITES - 1) {
            launch->full = true;
            return true;
        }
        launch->sprite = available_sprite(memory, PRIMARY_BASE, XTR_PRIMARY_SPRITES);
        if (!launch->sprite) return false;
    }
    const uint8_t *owner = span(memory, car, CAR_EXTENT + 2);
    const uint16_t extent = word(owner + CAR_EXTENT);
    launch->heading = word(owner + CAR_HEADING) >> 2;
    launch->scale = (uint16_t)((forward ? 4u : 5u) * extent);
    const uint32_t vector = memory.vectors + 2u * launch->heading;
    const int32_t scale = signed_word(launch->scale);
    const uint32_t sine = (uint32_t)(signed_word(word(span(memory, vector, 2))) * scale);
    const uint32_t cosine = (uint32_t)(signed_word(word(span(memory, vector + 0x168, 2))) * scale);
    const bool reverse = (word(owner + CAR_DIRECTION) & 0x8000u) != 0;
    launch->sine_offset = reverse ? 0u - sine : sine;
    launch->cosine_offset = reverse ? 0u - cosine : cosine;
    launch->x = longword(owner + CAR_X) + (forward ? launch->sine_offset : 0u - launch->sine_offset);
    launch->z = longword(owner + CAR_Z) + (forward ? 0u - launch->cosine_offset : launch->cosine_offset);
    set_word(last, (uint16_t)(previous + 1u));
    set_long(span(memory, LAUNCH_X, 4), launch->x);
    set_long(span(memory, LAUNCH_Z, 4), launch->z);

    uint8_t *sprite = span(memory, launch->sprite, XTR_EFFECT_OBJECT_BYTES);
    set_word(sprite + SPRITE_X, xtr_projectile_sprite_x(launch->x));
    set_word(sprite + SPRITE_HEIGHT, 0);
    set_word(sprite + SPRITE_Z, (uint16_t)(launch->z >> 17));
    return true;
}

bool xtr_allocate_projectile(XtrEffectMemory memory, uint32_t car, uint32_t sprite,
                             uint16_t kind, uint16_t heading, XtrProjectileAllocation *allocation)
{
    uint8_t *last = span(memory, PROJECTILE_LAST, 2);
    const uint16_t previous = word(last);
    uint8_t *slots = span(memory, PROJECTILE_BASE, XTR_PROJECTILE_SLOTS * XTR_PROJECTILE_BYTES);
    unsigned index = 0;
    if (!(previous & 0x8000u)) {
        while (index < XTR_PROJECTILE_SLOTS && word(slots + index * XTR_PROJECTILE_BYTES + SHOT_KIND))
            ++index;
        if (index == XTR_PROJECTILE_SLOTS)
            return false;
    }
    allocation->slot = PROJECTILE_BASE + index * XTR_PROJECTILE_BYTES;
    allocation->previous_last = previous;
    uint8_t *slot = slots + index * XTR_PROJECTILE_BYTES;
    set_word(last, (uint16_t)(previous + 1u));
    set_long(slot + SHOT_OWNER, car);
    set_long(slot + SHOT_SPRITE, sprite);
    set_word(slot + SHOT_KIND, kind);
    set_word(slot + SHOT_HEADING, heading);
    set_word(slot + SHOT_DELAY, 50);
    set_long(slot + SHOT_X, longword(span(memory, LAUNCH_X, 4)));
    set_long(slot + SHOT_Z, longword(span(memory, LAUNCH_Z, 4)));
    return true;
}

bool xtr_release_primary_projectile(XtrEffectMemory memory, uint32_t address, uint32_t sprite_address, bool mark_boundary,
                                    XtrReleasedProjectile *released)
{
    uint8_t *slot = span(memory, address, XTR_PROJECTILE_BYTES);
    xtr_retire_projectile(slot, span(memory, PROJECTILE_LAST, 2));
    released->sprite = sprite_address;
    uint8_t *sprite = span(memory, sprite_address, XTR_EFFECT_OBJECT_BYTES);
    uint8_t *last = span(memory, PRIMARY_LAST, 2);
    released->position = longword(sprite + SPRITE_X);
    set_long(span(memory, LAND_XZ, 4), released->position);
    bool ignored_extend;
    if (mark_boundary && !xtr_mark_primary_sprite_boundary(memory, &ignored_extend))
        return false;
    set_word(sprite + SPRITE_X, 0);
    released->previous_last = word(last);
    set_word(last, (uint16_t)(released->previous_last - 1u));
    return true;
}

bool xtr_park_projectile(XtrEffectMemory memory, uint32_t car, uint32_t position, uint16_t kind,
                          uint16_t launch_kind, XtrProjectileLaunch *launch, XtrProjectileAllocation *allocation)
{
    if (!xtr_launch_projectile_sprite(memory, car, false, launch))
        return false;
    if (launch->full)
        return true;
    if (!xtr_allocate_projectile(memory, car, launch->sprite, launch_kind, launch->heading, allocation))
        return false;

    uint8_t *sprite = span(memory, launch->sprite, XTR_EFFECT_OBJECT_BYTES);
    uint8_t *slot = span(memory, allocation->slot, XTR_PROJECTILE_BYTES);
    set_long(sprite + SPRITE_LINK, allocation->slot);
    set_word(sprite + SPRITE_KIND, kind);
    set_word(slot + SHOT_KIND, kind);
    set_word(slot + SHOT_LIFE, 8);
    set_word(slot + SHOT_DELAY, 0);
    set_long(sprite + SPRITE_X, position);
    set_word(sprite + SPRITE_HEIGHT, 0);
    set_long(sprite + SPRITE_ART, kind == 25 ? 0x9078f8 : 0x908556);
    return true;
}

bool xtr_land_moving_projectile(XtrEffectMemory memory, uint32_t address, uint32_t sprite_address,
                                uint16_t scan_counter, XtrProjectileLaunch *launch,
                                XtrProjectileAllocation *allocation)
{
    /* $918892 releases the moving sprite before reserving its parked
     * replacement. Either record can be reused by the allocator. */
    const uint8_t *slot = span(memory, address, XTR_PROJECTILE_BYTES);
    const uint32_t car = longword(slot + SHOT_OWNER);
    XtrReleasedProjectile released;
    if (!xtr_release_primary_projectile(memory, address, sprite_address, true, &released)) return false;
    return xtr_park_projectile(memory, car, released.position, 25, scan_counter, launch, allocation);
}

static bool allocate_course_effect(XtrEffectMemory memory, XtrEffectSpawn *spawn, bool pushed)
{
    uint8_t *last = span(memory, TRANSIENT_LAST, 2);
    const uint16_t previous = word(last);
    *spawn = (XtrEffectSpawn){.sprite = TRANSIENT_BASE, .original_sprite_last = previous};
    uint16_t next = (uint16_t)(previous + 1u);
    if (!(previous & 0x8000u)) {
        if (previous >= XTR_TRANSIENT_SPRITES)
            return false;
        if (previous == XTR_TRANSIENT_SPRITES - 1) {
            /* Both lists are reset together, preserving fields that
             * neither the renderer nor the clock uses while inactive. */
            for (unsigned i = 0; i < XTR_TRANSIENT_SPRITES; ++i)
                set_word(span(memory, TRANSIENT_BASE + i * XTR_EFFECT_OBJECT_BYTES + SPRITE_X, 2), UINT16_MAX);
            set_word(span(memory, CONTROLLER_LAST, 2), UINT16_MAX);
            uint8_t *slots = span(memory, CONTROLLER_BASE, XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES);
            for (unsigned i = 0; i < XTR_TRANSIENT_SLOTS; ++i)
                set_long(slots + i * XTR_TRANSIENT_BYTES + EFFECT_SPRITE, 0);
            next = 0;
        } else {
            if (pushed) {
                /* The pushed-prop search accepts zero as well as a negative X. */
                spawn->sprite = 0;
                for (unsigned i = 0; i < XTR_TRANSIENT_SPRITES; ++i) {
                    const uint32_t object = TRANSIENT_BASE + i * XTR_EFFECT_OBJECT_BYTES;
                    if (signed_word(word(span(memory, object + SPRITE_X, 2))) <= 0) {
                        spawn->sprite = object;
                        break;
                    }
                }
            } else {
                spawn->sprite = available_sprite(memory, TRANSIENT_BASE, XTR_TRANSIENT_SPRITES);
            }
            if (!spawn->sprite) return false;
        }
    }
    set_word(last, next);
    return true;
}

static bool allocate_transient_sprite(XtrEffectMemory memory, XtrEffectSpawn *spawn)
{
    return allocate_course_effect(memory, spawn, false);
}

static uint8_t *begin_transient_animation(XtrEffectMemory memory, XtrEffectSpawn *spawn, uint16_t kind)
{
    uint8_t *last = span(memory, CONTROLLER_LAST, 2);
    const uint16_t previous = word(last);
    uint8_t *slots = span(memory, CONTROLLER_BASE, XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES);
    unsigned index = 0;
    if (!(previous & 0x8000u)) {
        while (index < XTR_TRANSIENT_SLOTS && longword(slots + index * XTR_TRANSIENT_BYTES + EFFECT_SPRITE))
            ++index;
        if (index == XTR_TRANSIENT_SLOTS)
            return 0;
    }
    spawn->controller = CONTROLLER_BASE + index * XTR_TRANSIENT_BYTES;
    spawn->previous_controller_last = previous;
    uint8_t *slot = slots + index * XTR_TRANSIENT_BYTES;
    set_word(last, (uint16_t)(previous + 1u));
    set_long(slot + EFFECT_SPRITE, spawn->sprite);
    set_word(slot + EFFECT_KIND, kind);
    return slot;
}

static bool start_transient_animation(XtrEffectMemory memory, XtrEffectSpawn *spawn,
                                      uint16_t kind, uint16_t frame, uint16_t delay, bool looping)
{
    uint8_t *slot = begin_transient_animation(memory, spawn, kind);
    if (!slot) return false;
    set_word(slot + EFFECT_FRAME, frame);
    set_word(slot + EFFECT_DELAY, delay);
    if (looping) set_word(slot + EFFECT_PASSES, 5);
    return true;
}

static bool start_rising_debris(XtrEffectMemory memory, uint32_t car_address, XtrEffectSpawn *spawn, uint16_t *speed)
{
    uint8_t *animation = begin_transient_animation(memory, spawn, 1);
    if (!animation) return false;
    const uint8_t *car = span(memory, car_address, CAR_DIRECTION + 2);
    set_word(animation + EFFECT_HEADING, word(car + CAR_BODY_HEADING));
    *speed = word(car + CAR_DIRECTION);
    set_word(animation + EFFECT_SPEED, shift_signed_word(*speed, 4));
    set_word(animation + EFFECT_PASSES, 0);
    return true;
}

bool xtr_raise_primary_debris(XtrEffectMemory memory, uint32_t address, uint32_t car_address,
                              XtrEffectSpawn *spawn, uint16_t *speed)
{
    /* $914a1e preserves the whole sprite and seeds rising debris from
     * the struck car. It leaves the frame and delay words untouched. */
    if (!allocate_transient_sprite(memory, spawn)) return false;
    uint8_t *old = span(memory, address, XTR_EFFECT_OBJECT_BYTES);
    uint8_t *sprite = span(memory, spawn->sprite, XTR_EFFECT_OBJECT_BYTES);
    for (unsigned i = 0; i < XTR_EFFECT_OBJECT_BYTES; i += 4)
        set_long(sprite + i, longword(old + i));
    bool ignored_extend;
    if (!xtr_mark_primary_sprite_boundary(memory, &ignored_extend)) return false;
    set_word(old + SPRITE_X, 0);
    uint8_t *last = span(memory, PRIMARY_LAST, 2);
    set_word(last, (uint16_t)(word(last) - 1u));
    return start_rising_debris(memory, car_address, spawn, speed);
}

bool xtr_break_track_sprite(XtrEffectMemory memory, uint32_t address, uint32_t prototype_address,
                             uint32_t car, bool fade, XtrTrackDebris *debris)
{
    /* $914af6/$914c04 move track objects to the transient bank. Both
     * apply the prototype's signed offsets but only the rising arm
     * adds the sprite's previous height and uses its broken art. */
    *debris = (XtrTrackDebris){0};
    if (!allocate_transient_sprite(memory, &debris->spawn)) return false;
    const uint8_t *prototype = span(memory, prototype_address, 0x22);
    uint8_t *old = span(memory, address, XTR_EFFECT_OBJECT_BYTES);
    uint8_t *sprite = span(memory, debris->spawn.sprite, XTR_EFFECT_OBJECT_BYTES);
    const uint16_t z_offset = shift_signed_word(word(prototype + 8), 7);
    const uint16_t prototype_height = word(prototype + 0x10);
    debris->below_floor = (prototype_height & 0x8000u) != 0;
    const uint16_t height = debris->below_floor ? 0 : prototype_height >> 5;
    debris->vertical_or_offset = fade ? height : z_offset;
    set_word(sprite + SPRITE_X, (uint16_t)(word(old + SPRITE_X) + shift_signed_word(word(prototype), 7)));
    set_word(sprite + SPRITE_Z, (uint16_t)(word(old + SPRITE_Z) + z_offset));
    set_word(sprite + SPRITE_HEIGHT, fade ? height : (uint16_t)(height + word(old + SPRITE_HEIGHT)));
    set_word(old + SPRITE_X, 0);
    uint8_t *last = span(memory, TRACK_LAST, 2);
    set_word(last, (uint16_t)(word(last) - 1u));

    if (fade) {
        set_word(sprite + SPRITE_KIND, word(old + SPRITE_KIND));
        set_long(sprite + SPRITE_ART, memory.decay_sprite_bank + 0x40u);
        set_word(sprite + SPRITE_SUBFRAME, 0xfc18);
        return start_transient_animation(memory, &debris->spawn, UINT16_MAX, 3, 10, false);
    }
    const uint32_t broken = longword(prototype + 0x1e);
    set_word(sprite + SPRITE_KIND, broken ? 5 : 0);
    set_long(sprite + SPRITE_ART, broken ? broken : longword(prototype + 0x1a));
    set_word(sprite + SPRITE_SUBFRAME, broken ? 1 : UINT16_MAX);
    return start_rising_debris(memory, car, &debris->spawn, &debris->speed);
}

bool xtr_push_track_sprite(XtrEffectMemory memory, uint32_t object, uint32_t prototype_address,
                           uint32_t car_address, bool *extend)
{
    XtrEffectSpawn spawn;
    if (!allocate_course_effect(memory, &spawn, true)) return false;
    const uint8_t *prototype = span(memory, prototype_address, 0x22);
    uint8_t *old = span(memory, object, XTR_EFFECT_OBJECT_BYTES);
    uint8_t *sprite = span(memory, spawn.sprite, XTR_EFFECT_OBJECT_BYTES);
    set_long(sprite, longword(old));
    set_word(sprite + SPRITE_X, (uint16_t)(word(old + SPRITE_X) + shift_signed_word(word(prototype), 7)));
    set_word(sprite + SPRITE_Z, (uint16_t)(word(old + SPRITE_Z) + shift_signed_word(word(prototype + 8), 7)));
    const uint16_t height = word(prototype + 0x10);
    set_word(sprite + SPRITE_HEIGHT, height & 0x8000u ? 0 : height >> 5);
    set_long(sprite + SPRITE_ART, longword(prototype + 0x1e));
    set_word(sprite + SPRITE_SUBFRAME, UINT16_MAX);
    set_word(old + SPRITE_X, 0);
    uint8_t *last = span(memory, TRACK_LAST, 2);
    set_word(last, (uint16_t)(word(last) - 1u));

    uint8_t *car = span(memory, car_address, CAR_CUE + 1);
    uint8_t *slot = begin_transient_animation(memory, &spawn, 2);
    if (!slot) return false;
    set_word(slot + EFFECT_HEADING, word(car + CAR_BODY_HEADING));
    const uint16_t reduced = shift_signed_word(word(car + CAR_DIRECTION), 2);
    set_word(car + CAR_DIRECTION, reduced);
    set_word(slot + EFFECT_SPEED, shift_signed_word(reduced, 3));
    set_word(slot + EFFECT_PASSES, 0);
    set_long(slot + EFFECT_FRAME, 0);
    *extend = (reduced & 4u) != 0;
    car[CAR_CUE] = 10;
    *span(memory, 0x9202b0, 1) = 10;
    return true;
}

bool xtr_replace_projectile_sprite(XtrEffectMemory memory, uint32_t address, bool short_animation,
                                   XtrEffectSpawn *spawn)
{
    /* $914cfc/$914dda transfer the old sprite before clearing its X. */
    if (!allocate_transient_sprite(memory, spawn)) return false;
    uint8_t *old = span(memory, address, XTR_EFFECT_OBJECT_BYTES);
    uint8_t *sprite = span(memory, spawn->sprite, XTR_EFFECT_OBJECT_BYTES);
    set_word(sprite + SPRITE_KIND, 0);
    set_long(sprite + SPRITE_X, longword(old + SPRITE_X));
    set_word(sprite + SPRITE_HEIGHT, word(old + SPRITE_HEIGHT));
    bool ignored_extend;
    if (!xtr_mark_primary_sprite_boundary(memory, &ignored_extend))
        return false;
    set_word(old + SPRITE_X, 0);
    uint8_t *last = span(memory, PRIMARY_LAST, 2);
    set_word(last, (uint16_t)(word(last) - 1u));
    set_long(sprite + SPRITE_ART, short_animation ? 0x906472 : memory.decay_sprite_bank + 0x40u);
    set_word(sprite + SPRITE_SUBFRAME, short_animation ? UINT16_MAX : 0xfc18);
    return start_transient_animation(memory, spawn, short_animation ? 3 : UINT16_MAX,
                                     short_animation ? 4 : 3, short_animation ? 10 : 8, false);
}

bool xtr_spawn_track_effect(XtrEffectMemory memory, uint32_t x, uint32_t z, uint32_t art, XtrEffectSpawn *spawn)
{
    if (!allocate_transient_sprite(memory, spawn)) return false;
    uint8_t *sprite = span(memory, spawn->sprite, XTR_EFFECT_OBJECT_BYTES);
    set_word(sprite + SPRITE_KIND, 0);
    set_word(sprite + SPRITE_X, (uint16_t)(x >> 17));
    set_word(sprite + SPRITE_Z, (uint16_t)(z >> 17));
    set_word(sprite + SPRITE_HEIGHT, 0);
    set_long(sprite + SPRITE_ART, art);
    set_word(sprite + SPRITE_SUBFRAME, UINT16_MAX);
    return start_transient_animation(memory, spawn, 4, 10, 3, true);
}

static void set_wreck_mode(uint8_t *car, uint16_t clock)
{
    set_word(car + CAR_SPIN, 0);
    set_word(car + CAR_MODE, 19);
    set_word(car + CAR_MODE_CLOCK, clock);
    set_word(car + CAR_RECOVERY, 250);
}

bool xtr_trigger_car_wreck(XtrEffectMemory memory, uint32_t address, XtrCarWreck *wreck)
{
    /* $91505e: both cues fire even when an active item prevents a wreck. */
    uint8_t *car = span(memory, address, CAR_RECOVERY + 2);
    car[CAR_CUE] = 6;
    *span(memory, 0x9202b0, 1) = 6;
    *wreck = (XtrCarWreck){.x = longword(car + CAR_X), .z = longword(car + CAR_Z),
                           .suppressed = word(car + CAR_ITEM) == 0xfffb};
    if (wreck->suppressed) return true;

    set_wreck_mode(car, 80);
    set_word(car + CAR_DIRECTION, 0);
    car[CAR_DAMAGE_FLAGS] |= 1;
    if (!allocate_transient_sprite(memory, &wreck->effect))
        return false;
    uint8_t *sprite = span(memory, wreck->effect.sprite, XTR_EFFECT_OBJECT_BYTES);
    const uint16_t height = word(car + CAR_HEIGHT);
    const uint16_t half_height = (uint16_t)((height >> 1) | (height & 0x8000u));
    set_word(sprite + SPRITE_X, (uint16_t)(wreck->x >> 17));
    set_word(sprite + SPRITE_Z, (uint16_t)(wreck->z >> 17));
    set_word(sprite + SPRITE_HEIGHT, half_height);
    set_word(sprite + SPRITE_KIND, 0);

    const bool alternate_art = word(span(memory, 0x90fb20, 2)) && word(car + CAR_SLOT);
    wreck->art_or_height = alternate_art ? half_height : word(car + CAR_ART);
    const uint32_t art = alternate_art ? 0x906472 : memory.decay_sprite_bank +
                                                  (uint32_t)(8 * signed_word(wreck->art_or_height));
    set_long(sprite + SPRITE_ART, art);
    set_word(sprite + SPRITE_SUBFRAME, alternate_art ? UINT16_MAX : 0xfc18);
    return start_transient_animation(memory, &wreck->effect, alternate_art ? 3 : 0, 4, 10, false);
}

void xtr_set_quiet_wreck_mode(XtrEffectMemory memory, uint32_t address)
{
    uint8_t *car = span(memory, address, CAR_RECOVERY + 2);
    set_wreck_mode(car, 0);
    set_long(car + CAR_DIRECTION, 0);
}

void xtr_clear_car_collision_motion(XtrEffectMemory memory, uint32_t address, uint32_t *x, uint32_t *z)
{
    uint8_t *car = span(memory, address, CAR_Z + 4);
    *x = longword(car + CAR_X);
    *z = longword(car + CAR_Z);
    set_long(car + CAR_COLLISION_MOTION, 0);
}
