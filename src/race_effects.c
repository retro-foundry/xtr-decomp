#include "race_effects.h"

enum {
    SLOT_KIND = 0, SLOT_OBJECT = 2, SLOT_FRAME = 6, SLOT_DELAY = 8, SLOT_RISE = 10,
    SLOT_SPEED = 14, SLOT_HEADING = 16,
    OBJECT_X = 2, OBJECT_Z = 4, OBJECT_HEIGHT = 6, OBJECT_ART = 8, OBJECT_SUBFRAME = 14,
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

static uint16_t decrement(uint8_t *p, unsigned amount)
{
    const uint16_t next = (uint16_t)(word(p) - amount);
    set_word(p, next);
    return next;
}

static void retire(uint8_t *slot, uint8_t *object, XtrTransientState *state,
                   bool clear_height, bool clear_object)
{
    set_long(slot + SLOT_OBJECT, 0);
    --state->active_last;
    if (clear_height)
        set_word(object + OBJECT_HEIGHT, 0);
    if (clear_object) {
        set_word(object + OBJECT_X, 0);
        --state->object_last;
    }
}

static int32_t motion_delta(int32_t vector, int32_t speed)
{
    const int32_t product = vector * speed;
    /* ASR.L #17 rounds a negative product toward minus infinity. */
    return product < 0 ? -((-product + 131071) / 131072) : product / 131072;
}

static bool move_effect(XtrEffectMemory memory, uint8_t *object, uint16_t heading, int32_t speed)
{
    const uint32_t vector = memory.vectors + (uint32_t)(2 * signed_word(heading));
    const int32_t sine = signed_word(word(memory.memory(memory.context, vector, 2)));
    const int32_t cosine = signed_word(word(memory.memory(memory.context, vector + 0x168, 2)));
    const uint16_t x = (uint16_t)(word(object + OBJECT_X) + motion_delta(sine, speed));
    set_word(object + OBJECT_X, x);
    if (x & 0x8000u)
        return false;
    const uint16_t z = (uint16_t)(word(object + OBJECT_Z) - motion_delta(cosine, speed));
    set_word(object + OBJECT_Z, z);
    return !(z & 0x8000u);
}

static void tick_decay(XtrEffectMemory memory, uint8_t *slot, uint8_t *object, XtrTransientState *state)
{
    /* $9183ba: decay effects sink and advance through the shared
     * sprite bank. Kind zero leaves the spent object in place. */
    if (decrement(object + OBJECT_HEIGHT, 2) & 0x8000u)
        set_word(object + OBJECT_HEIGHT, 0);
    if (!(decrement(slot + SLOT_DELAY, 1) & 0x8000u))
        return;
    const uint16_t frame = decrement(slot + SLOT_FRAME, 1);
    if (!frame) {
        const bool remove = word(slot + SLOT_KIND) != 0;
        retire(slot, object, state, true, remove);
        if (remove)
            return;
    }
    const uint16_t sprite = (uint16_t)(11u - frame);
    set_long(object + OBJECT_ART, memory.decay_sprite_bank + (uint32_t)(8 * signed_word(sprite)));
    set_word(slot + SLOT_DELAY, 5);
}

static void tick_rising(XtrEffectMemory memory, uint8_t *slot, uint8_t *object, XtrTransientState *state)
{
    /* $918294: lift grows by twelve each field. The shifted word is
     * applied before motion and the height limit is inclusive. */
    const uint16_t rise = (uint16_t)(word(slot + SLOT_RISE) + 12u);
    set_word(slot + SLOT_RISE, rise);
    const uint16_t height = (uint16_t)(word(object + OBJECT_HEIGHT) + (rise >> 5));
    if (signed_word(height) >= 200) {
        retire(slot, object, state, true, true);
        return;
    }
    set_word(object + OBJECT_HEIGHT, height);
    if (!move_effect(memory, object, word(slot + SLOT_HEADING), signed_word(word(slot + SLOT_SPEED))))
        retire(slot, object, state, true, true);
}

static void tick_broken_prop(XtrEffectMemory memory, uint8_t *slot, uint8_t *object, XtrTransientState *state)
{
    const int32_t speed = signed_word(word(slot + SLOT_SPEED));
    if (speed <= 9 && (decrement(slot + SLOT_DELAY, 1) & 0x8000u)) {
        const uint32_t art = longword(object + OBJECT_ART);
        const uint8_t *header = memory.memory(memory.context, art, 6);
        const uint16_t frame = (uint16_t)(word(slot + SLOT_FRAME) + 1u);
        if (signed_word(frame) >= signed_word(word(header))) {
            retire(slot, object, state, true, false);
            return;
        }
        set_word(slot + SLOT_FRAME, frame);
        set_word(object + OBJECT_SUBFRAME, (uint16_t)(0u - 1u - frame));
        set_word(slot + SLOT_DELAY, word(header + 4));
    }
    if (decrement(object + OBJECT_HEIGHT, 3) & 0x8000u)
        set_word(object + OBJECT_HEIGHT, 0);
    if (!longword(slot + SLOT_SPEED))
        return;

    /* $918350/$918362: keep the old signed speed for this step. The
     * negative arm clears the whole pair on zero; the positive arm
     * leaves the heading in place until speed crosses below zero. */
    const uint16_t heading = word(slot + SLOT_HEADING);
    const uint16_t decayed = (uint16_t)(speed + (speed < 0 ? 3 : -3));
    if ((decayed & 0x8000u) == (speed < 0 ? 0x8000u : 0))
        set_word(slot + SLOT_SPEED, decayed);
    else
        set_long(slot + SLOT_SPEED, 0);
    if (!move_effect(memory, object, heading, speed))
        retire(slot, object, state, true, true);
}

static void tick_short_animation(uint8_t *slot, uint8_t *object, XtrTransientState *state)
{
    /* $91838e: mutate the visible frame even on the expiry field. */
    if (!(decrement(slot + SLOT_DELAY, 1) & 0x8000u))
        return;
    const uint16_t frame = decrement(slot + SLOT_FRAME, 1);
    if (!frame)
        retire(slot, object, state, false, false);
    set_word(object + OBJECT_SUBFRAME, (uint16_t)(frame - 5u));
    set_word(slot + SLOT_DELAY, 5);
}

static void tick_looping_animation(uint8_t *slot, uint8_t *object, XtrTransientState *state)
{
    /* $91824c: the rolling frame and number of passes are independent. */
    if (!(decrement(slot + SLOT_DELAY, 1) & 0x8000u))
        return;
    uint16_t frame = decrement(slot + SLOT_FRAME, 1);
    if (frame & 0x8000u) {
        frame = 10;
        set_word(slot + SLOT_FRAME, frame);
        if (decrement(slot + SLOT_RISE, 1) & 0x8000u) {
            retire(slot, object, state, false, true);
            return;
        }
    }
    set_word(object + OBJECT_SUBFRAME, (uint16_t)(frame - 11u));
    set_word(slot + SLOT_DELAY, 3);
}

bool xtr_tick_transient_effects(XtrEffectMemory memory, XtrTransientState *state,
                              uint8_t slots[XTR_TRANSIENT_SLOTS * XTR_TRANSIENT_BYTES])
{
    if (state->active_last & 0x8000u)
        return true;
    unsigned left = state->active_last + 1u;
    if (left > XTR_TRANSIENT_SLOTS)
        return false;
    /* $918204: count live slots, not physical positions. The increment
     * at $91821a cancels DBRA for empty entries. Retire against the live
     * count but keep the iteration count taken on entry. */
    for (unsigned i = 0; i < XTR_TRANSIENT_SLOTS; ++i) {
        uint8_t *slot = slots + i * XTR_TRANSIENT_BYTES;
        const uint32_t address = longword(slot + SLOT_OBJECT);
        if (!address)
            continue;
        uint8_t *object = memory.memory(memory.context, address, XTR_EFFECT_OBJECT_BYTES);
        const uint16_t kind = word(slot + SLOT_KIND);
        switch (signed_word(kind)) {
        case 1: tick_rising(memory, slot, object, state); break;
        case 2: tick_broken_prop(memory, slot, object, state); break;
        case 3: tick_short_animation(slot, object, state); break;
        case 4: tick_looping_animation(slot, object, state); break;
        default:
            if (signed_word(kind) > 0)
                return false;
            tick_decay(memory, slot, object, state);
            break;
        }
        if (!--left) {
            state->visited = i + 1;
            state->last_object = address;
            state->last_kind = kind;
            return true;
        }
    }
    return false;
}

enum { DUST_RECORDS = 30, DUST_KIND = 0, DUST_X = 2, DUST_Y = 6, DUST_Y_STEP = 8,
       DUST_SPRITE = 10, DUST_BIRTH = 12 };

static bool tick_particle(uint8_t *particle, uint32_t field, uint16_t effect_clock)
{
    const uint16_t age = (uint16_t)(field - longword(particle + DUST_BIRTH));
    uint16_t frame;
    switch (word(particle + DUST_KIND)) {
    case 0xffffu:
        frame = age >> 1;
        if (frame >= 5) return false;
        break;
    case 0xfff6u:
        frame = (effect_clock >> 1) & 3u;
        if (signed_word(age) >= 20) return false;
        break;
    default: {
        static const uint8_t frames[] = {0, 1, 1, 2, 2}; // Original table at $918a12.
        const uint16_t height = word(particle + DUST_Y);
        if (height) {
            const uint16_t y = (uint16_t)(height + word(particle + DUST_Y_STEP));
            set_word(particle + DUST_Y, y & 0x8000u ? 0 : y);
            const uint16_t velocity = decrement(particle + DUST_Y_STEP, 37);
            if (signed_word(velocity) < -148) return false;
        }
        const unsigned index = age >> 2;
        if (index >= sizeof frames) return false;
        frame = frames[index];
        break;
    }
    }
    set_word(particle + DUST_SPRITE, frame);
    return true;
}

bool xtr_tick_race_dust(uint8_t dust[XTR_DUST_CARS * XTR_DUST_BANK_BYTES], uint32_t field, uint16_t effect_clock)
{
    /* $918994: each of eight banks has its own live count-minus-one.
     * Zero X is a hole. Negative X consumes a slot without being drawn.
     * The final marker is placed past the last visited slot even if
     * that particle expired on this field. */
    for (unsigned car = 0; car < XTR_DUST_CARS; ++car) {
        uint8_t *bank = dust + XTR_DUST_BANK_BYTES * car;
        const uint16_t count = word(bank);
        if (count & 0x8000u) continue;
        unsigned left = count + 1u;
        if (left > DUST_RECORDS) return false;
        for (unsigned i = 0; i < DUST_RECORDS; ++i) {
            uint8_t *particle = bank + 2 + i * XTR_EFFECT_OBJECT_BYTES;
            const uint16_t x = word(particle + DUST_X);
            if (!x) continue;
            if (!(x & 0x8000u) && !tick_particle(particle, field, effect_clock)) {
                set_word(particle + DUST_X, 0);
                decrement(bank, 1);
            }
            if (!--left) {
                set_word(particle + XTR_EFFECT_OBJECT_BYTES + DUST_X, UINT16_MAX);
                break;
            }
        }
        if (left) return false;
    }
    return true;
}

enum {
    SHOT_KIND = 0, SHOT_OBJECT = 2, SHOT_HEADING = 10, SHOT_X = 16, SHOT_Z = 20,
    SHOT_LIFE = 28, SHOT_OWNER = 30, SHOT_DELAY = 34,
    CAR_EFFECT = 0x20, CAR_EFFECT_ACTIVE = 0x2c, CAR_PROFILE = 0x30, CAR_HANDLING = 0x40,
};

int xtr_next_projectile(XtrProjectileScan *scan, const uint8_t slots[XTR_PROJECTILE_SLOTS * XTR_PROJECTILE_BYTES])
{
    /* $91842c: the active count is captured once. Empty slots do not
     * consume it and a replacement created by a callback cannot extend it. */
    if (!scan->remaining)
        return XTR_PROJECTILES_DONE;
    if (scan->cursor > XTR_PROJECTILE_SLOTS || scan->remaining > XTR_PROJECTILE_SLOTS - scan->cursor)
        return XTR_PROJECTILES_INVALID;
    while (scan->cursor < XTR_PROJECTILE_SLOTS) {
        const unsigned index = scan->cursor++;
        if (word(slots + index * XTR_PROJECTILE_BYTES + SHOT_KIND)) {
            --scan->remaining;
            return (int)index;
        }
    }
    return XTR_PROJECTILES_INVALID;
}

XtrProjectileClock xtr_tick_projectile_clock(uint8_t slot[XTR_PROJECTILE_BYTES])
{
    /* The collision delay stops at -1; the lifetime expires when
     * its separately decremented word becomes negative. */
    if (!(word(slot + SHOT_DELAY) & 0x8000u))
        decrement(slot + SHOT_DELAY, 1);
    const uint16_t previous = word(slot + SHOT_LIFE);
    const uint16_t life = decrement(slot + SHOT_LIFE, 1);
    return (XtrProjectileClock){previous, life, (life & 0x8000u) != 0};
}

uint32_t xtr_retire_projectile(uint8_t slot[XTR_PROJECTILE_BYTES], uint8_t active_last[2])
{
    /* $91844a keeps the linked object address for the burst callback. */
    const uint32_t object = longword(slot + SHOT_OBJECT);
    set_word(slot + SHOT_KIND, 0);
    decrement(active_last, 1);
    return object;
}

XtrProjectileMove xtr_move_straight_projectile(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                                             uint16_t speed)
{
    const uint16_t heading = word(slot + SHOT_HEADING);
    const uint32_t vector = memory.vectors + (uint32_t)(2 * signed_word(heading));
    const int32_t sine = signed_word(word(memory.memory(memory.context, vector, 2)));
    const int32_t cosine = signed_word(word(memory.memory(memory.context, vector + 0x168, 2)));
    const uint32_t x = longword(slot + SHOT_X) + (uint32_t)(sine * (int32_t)speed);
    const uint32_t z = longword(slot + SHOT_Z) - (uint32_t)(cosine * (int32_t)speed);
    const bool on_course = !((x | z) & UINT32_C(0x80000000));
    if (on_course) {
        uint8_t *object = memory.memory(memory.context, longword(slot + SHOT_OBJECT), XTR_EFFECT_OBJECT_BYTES);
        set_long(slot + SHOT_X, x);
        set_long(slot + SHOT_Z, z);
        set_word(object + OBJECT_X, (uint16_t)(x >> 17));
        set_word(object + OBJECT_Z, (uint16_t)(z >> 17));
    }
    return (XtrProjectileMove){x, z, heading, on_course};
}

void xtr_tick_car_effect(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                         uint8_t active_last[2], uint32_t handling_table, bool restore_handling)
{
    uint8_t *car = memory.memory(memory.context, longword(slot + SHOT_OWNER), CAR_HANDLING + 2);
    if (word(car + CAR_EFFECT_ACTIVE) && word(slot + SHOT_LIFE))
        return;
    xtr_retire_projectile(slot, active_last);
    if (restore_handling) {
        const uint32_t profile = handling_table + 0x2cu * word(car + CAR_PROFILE);
        set_word(car + CAR_HANDLING, word(memory.memory(memory.context, profile, 2)));
    }
    set_word(car + CAR_EFFECT, 0);
    set_word(car + CAR_EFFECT_ACTIVE, 0);
}

void xtr_flash_projectile(XtrEffectMemory memory, const uint8_t slot[XTR_PROJECTILE_BYTES],
                           uint16_t field_effect, uint32_t dark_art, uint32_t light_art)
{
    if (!(field_effect & 1u)) return;
    uint8_t *object = memory.memory(memory.context, longword(slot + SHOT_OBJECT), XTR_EFFECT_OBJECT_BYTES);
    set_long(object + OBJECT_ART, longword(object + OBJECT_ART) == dark_art ? light_art : dark_art);
}
