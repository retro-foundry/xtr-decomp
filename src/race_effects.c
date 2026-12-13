#include "race_effects.h"
#include "race_ai.h"
#include "race_random.h"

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

enum { DUST_RECORDS = 30, DUST_KIND = 0, DUST_X = 2, DUST_Z = 4, DUST_Y = 6, DUST_Y_STEP = 8,
       DUST_SPRITE = 10, DUST_BIRTH = 12 };

static bool spawn_dust_particle(XtrEffectMemory memory, const uint8_t *car, uint32_t x, uint32_t z,
                                uint16_t kind, bool raised, unsigned side, XtrTrailEmission *emission)
{
    /* The renderer consumes these negative X markers before the clock
     * sees a drawable X. Zero and -1 are the only reusable markers. */
    uint8_t *bank = memory.memory(memory.context, emission->bank, XTR_DUST_BANK_BYTES);
    const uint16_t previous = word(bank);
    emission->previous_last = previous;
    emission->record += 2;
    if (previous == DUST_RECORDS - 1) {
        emission->action = XTR_TRAIL_FULL;
        return true;
    }
    unsigned index = 0;
    if (!(previous & 0x8000u)) {
        for (; index < DUST_RECORDS; ++index) {
            const uint16_t marker = word(bank + 2 + index * XTR_EFFECT_OBJECT_BYTES + DUST_X);
            if (!marker || marker == UINT16_MAX) break;
        }
        if (index == DUST_RECORDS) return false;
    }
    const unsigned offset = index * XTR_EFFECT_OBJECT_BYTES;
    emission->record += offset;
    uint8_t *particle = bank + 2 + offset;
    set_word(bank, (uint16_t)(previous + 1u));
    set_word(particle + DUST_KIND, kind);
    set_word(particle + DUST_SPRITE, 0);
    set_word(particle + DUST_Y, raised ? word(memory.memory(memory.context, 0x902356, 2)) : 0);
    if (word(car + 0x1a)) {
        emission->action = XTR_TRAIL_SIDE;
        set_word(particle + DUST_Y_STEP, (uint16_t)side);
        set_word(particle + DUST_X, 0xfffe);
        return true;
    }

    uint16_t heading = (uint16_t)((word(car + 0x5d) >> 2) + 90u);
    if (heading >= 720) heading -= 720;
    if (side) heading = (uint16_t)(heading >= 180 ? heading - 180 : heading + 540);
    const uint32_t vector = memory.vectors + 2u * heading;
    const int32_t x_offset = signed_word(word(memory.memory(memory.context, vector + 0x2d0, 2))) * 96;
    const int32_t z_offset = signed_word(word(memory.memory(memory.context, vector + 0x168, 2))) * 96;
    emission->action = XTR_TRAIL_POSITION;
    emission->heading = heading;
    emission->x = x + (uint32_t)x_offset;
    emission->z = z + (uint32_t)z_offset;
    set_long(particle + DUST_BIRTH, emission->field);
    set_word(particle + DUST_X, 0xfffd);
    set_word(particle + DUST_Y_STEP, (uint16_t)(emission->x >> 17));
    set_word(particle + DUST_Z, (uint16_t)(emission->z >> 17));
    return true;
}

bool xtr_emit_car_trail(XtrEffectMemory memory, uint32_t car_address, uint32_t x, uint32_t z, XtrTrailEmission *emission)
{
    /* $914f88 places one record on phases zero and four. */
    const uint8_t *car = memory.memory(memory.context, car_address, 0x5f);
    const uint32_t address = longword(car + 0x16);
    *emission = (XtrTrailEmission){.bank = address, .record = address};
    if (!address) return true;
    emission->field = longword(memory.memory(memory.context, 0x8e14b6, 4));
    const unsigned phase = emission->field & 7u;
    if (phase != 0 && phase != 4) {
        emission->action = XTR_TRAIL_OFF_FIELD;
        return true;
    }
    return spawn_dust_particle(memory, car, x, z, word(car + 0x0e), true, phase >> 2, emission);
}

bool xtr_emit_surface_spray(XtrEffectMemory memory, uint32_t car_address, uint32_t material, uint32_t x, uint32_t z,
                           uint16_t speed, XtrSurfaceSpray *spray)
{
    const uint8_t *car = memory.memory(memory.context, car_address, 0x6c);
    const uint32_t address = longword(car + 0x16);
    *spray = (XtrSurfaceSpray){.trail = {.bank = address, .record = address}};
    if (!address) return true;
    const uint32_t field = longword(memory.memory(memory.context, 0x8e14b6, 4));
    spray->trail.field = field;
    spray->trail.action = XTR_TRAIL_OFF_FIELD;
    spray->speed = speed & 0x8000u ? (uint16_t)(0u - speed) : speed;

    /* Launch and the indicated item states use the boost wake. A boost
     * item already in state 21 uses the ordinary surface rules instead. */
    bool boosted = word(car + 4) == 10;
    if (!boosted) {
        const uint16_t item = word(car + 0x2c);
        spray->read_source = true;
        spray->source = item;
        boosted = item == 0xfffa || (item == 0xfffb && word(car + 0x20) != 21);
    }
    bool raised = false;
    uint16_t kind = 0xfff6;
    spray->minimum = 480;
    if (!boosted) {
        const uint16_t surface = word(memory.memory(memory.context, material + 6, 2));
        spray->source = surface;
        raised = surface != 0;
        kind = raised ? surface : 0xffff;
        if (!raised) spray->minimum = 960;
    }
    if (signed_word(spray->speed) < spray->minimum) {
        spray->gate = XTR_SPRAY_SPEED_GATE;
        return true;
    }
    if (!boosted) {
        const bool racing = !(field & 0x80000000u) && field > 220;
        spray->slip = word(car + 0x6a);
        const bool slipping = signed_word(spray->slip) >= 28;
        if (!raised && racing && !slipping) {
            spray->gate = XTR_SPRAY_SLIP_GATE;
            return true;
        }
        if (raised) {
            spray->side_bit = racing && !slipping ? 2 : 1;
            const unsigned mask = (2u << spray->side_bit) - 1u;
            const uint16_t clock = spray->side_bit == 2 ? word(memory.memory(memory.context, 0x8e14c8, 2)) :
                                   (uint16_t)field;
            spray->phase = (uint16_t)(clock & mask);
            if (spray->phase != 0 && spray->phase != 1u << spray->side_bit) {
                spray->gate = XTR_SPRAY_PHASE_GATE;
                return true;
            }
        }
    }
    return spawn_dust_particle(memory, car, x, z, kind, raised, (field >> spray->side_bit) & 1u, &spray->trail);
}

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
    SHOT_KIND = 0, SHOT_OBJECT = 2, SHOT_SPEED = 8, SHOT_HEADING = 10,
    SHOT_TARGET = 12, SHOT_WAYPOINT = 12, SHOT_Y_VELOCITY = 12, SHOT_X = 16, SHOT_Z = 20,
    SHOT_CUE_CLOCK = 24, SHOT_CLOSEST = 24, SHOT_Y = 24,
    SHOT_LIFE = 28, SHOT_OWNER = 30, SHOT_DELAY = 34,
    CAR_EFFECT = 0x20, CAR_EFFECT_ACTIVE = 0x2c, CAR_PROFILE = 0x30, CAR_HANDLING = 0x40,
    CAR_FIXED_X = 0x6c, CAR_FIXED_Z = 0x70, CAR_CUE = 0xb4,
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

static XtrProjectileMove move_projectile(XtrEffectMemory memory, uint8_t *slot, int32_t speed, bool bounded)
{
    const uint16_t heading = word(slot + SHOT_HEADING);
    const uint32_t vector = memory.vectors + (uint32_t)(2 * signed_word(heading));
    const int32_t sine = signed_word(word(memory.memory(memory.context, vector, 2)));
    const int32_t cosine = signed_word(word(memory.memory(memory.context, vector + 0x168, 2)));
    const uint32_t x = longword(slot + SHOT_X) + (uint32_t)(sine * speed);
    const uint32_t z = longword(slot + SHOT_Z) - (uint32_t)(cosine * speed);
    const bool on_course = !bounded || !((x | z) & UINT32_C(0x80000000));
    if (on_course) {
        uint8_t *object = memory.memory(memory.context, longword(slot + SHOT_OBJECT), XTR_EFFECT_OBJECT_BYTES);
        set_long(slot + SHOT_X, x);
        set_long(slot + SHOT_Z, z);
        set_word(object + OBJECT_X, xtr_projectile_sprite_x(x));
        set_word(object + OBJECT_Z, (uint16_t)(z >> 17));
    }
    return (XtrProjectileMove){x, z, heading, on_course};
}

XtrProjectileMove xtr_move_straight_projectile(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                                             uint16_t speed)
{
    return move_projectile(memory, slot, speed, true);
}

static uint16_t read_angle(void *context, int32_t offset)
{
    const XtrEffectMemory *memory = context;
    return word(memory->memory(memory->context, memory->angles + (uint32_t)offset, 2));
}

static int32_t half_delta(uint32_t target, uint32_t origin)
{
    const int32_t delta = signed_word((uint16_t)((target - origin) >> 16));
    return delta >= 0 ? delta / 2 : (delta - 1) / 2;
}

XtrProjectileMove xtr_tick_homing_projectile(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                                             uint16_t race_mode)
{
    /* $9184b6: target position differences are reduced before squaring.
     * The warning belongs to the target car, not the launching car. */
    uint8_t *car = memory.memory(memory.context, longword(slot + SHOT_TARGET), CAR_CUE + 1);
    const int32_t dx = half_delta(longword(car + CAR_FIXED_X), longword(slot + SHOT_X));
    const int32_t dz = half_delta(longword(car + CAR_FIXED_Z), longword(slot + SHOT_Z));
    const int32_t distance = dx * dx + dz * dz;
    const int32_t period = distance <= 130 * 130 ? 2 : distance <= 220 * 220 ? 5 :
                           distance <= 290 * 290 ? 10 : distance <= 380 * 380 ? 15 : 20;
    const uint16_t clock = (uint16_t)(word(slot + SHOT_CUE_CLOCK) + 1u);
    const bool cue = signed_word(clock) >= period;
    set_word(slot + SHOT_CUE_CLOCK, cue ? 0 : clock);
    if (cue) car[CAR_CUE] = 14;

    const int32_t heading = word(slot + SHOT_HEADING);
    int32_t turn = xtr_bearing_from_delta(dx, dz, read_angle, &memory) - heading;
    if (turn > 360) turn -= 720;
    if (turn <= -360) turn += 720; /* A tie turns in the positive direction. */
    if (turn > 4) turn = 4;
    if (turn < -4) turn = -4;
    set_word(slot + SHOT_HEADING, (uint16_t)((heading + turn + 720) % 720));
    return move_projectile(memory, slot, race_mode & 0x8000u ? 61 : 67, true);
}

void xtr_roll_waypoint_cue(uint8_t seed[4], uint8_t *cue)
{
    /* Only kind 12 performs this draw, before sharing kind 2's motion. */
    uint32_t state = longword(seed);
    const uint16_t draw = xtr_race_random(&state, 400);
    set_long(seed, state);
    if (!draw) *cue = 8;
}

void xtr_tick_waypoint_projectile(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                                 uint32_t waypoints, uint16_t count)
{
    /* $91860a: these follow the course points even across a sign change.
     * Advance only when distance rises by at least 100 since its minimum. */
    const XtrProjectileMove move = move_projectile(memory, slot, 72, false);
    const uint16_t x = (uint16_t)(move.x >> 17), z = (uint16_t)(move.z >> 17);
    uint16_t index = word(slot + SHOT_WAYPOINT);
    uint32_t address = waypoints + (uint32_t)(4 * signed_word(index));
    const uint8_t *point = memory.memory(memory.context, address, 4);
    const int32_t dx = signed_word((uint16_t)(x - word(point)));
    const int32_t dz = signed_word((uint16_t)(z - word(point + 2)));
    const uint32_t distance = (uint32_t)(dx * dx) + (uint32_t)(dz * dz);
    const uint32_t closest = longword(slot + SHOT_CLOSEST);
    const uint32_t sign = UINT32_C(0x80000000);
    if ((distance ^ sign) <= (closest ^ sign)) {
        set_long(slot + SHOT_CLOSEST, distance);
        return;
    }
    if (((distance - closest) ^ sign) < (100u ^ sign))
        return;

    set_long(slot + SHOT_CLOSEST, INT32_MAX);
    ++index;
    address += 4;
    if (signed_word(index) >= signed_word(count)) {
        index = 0;
        address = waypoints;
    }
    set_word(slot + SHOT_WAYPOINT, index);
    point = memory.memory(memory.context, address, 4);
    set_word(slot + SHOT_HEADING, xtr_bearing_from_delta(signed_word((uint16_t)(word(point) - x)),
                                                       signed_word((uint16_t)(word(point + 2) - z)),
                                                       read_angle, &memory));
}

XtrProjectileArc xtr_tick_ballistic_projectile(XtrEffectMemory memory, uint8_t slot[XTR_PROJECTILE_BYTES],
                                               uint8_t active_last[2], bool moving)
{
    const XtrProjectileMove move = move_projectile(memory, slot,
                                                  moving ? signed_word(word(slot + SHOT_SPEED)) : 20, false);
    const uint16_t height = (uint16_t)(word(slot + SHOT_Y) + word(slot + SHOT_Y_VELOCITY));
    const bool landed = (height & 0x8000u) != 0;
    if (!landed || !moving) {
        uint8_t *object = memory.memory(memory.context, longword(slot + SHOT_OBJECT), XTR_EFFECT_OBJECT_BYTES);
        if (landed) {
            xtr_retire_projectile(slot, active_last);
            set_word(object + OBJECT_HEIGHT, 0);
        } else {
            set_word(slot + SHOT_Y, height);
            set_word(object + OBJECT_HEIGHT, height >> 7);
            decrement(slot + SHOT_Y_VELOCITY, 37);
        }
    }
    return (XtrProjectileArc){move, height, landed};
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
