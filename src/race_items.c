#include "race_items.h"
#include "race_random.h"

enum {
    CAR_DRIVER = 2, CAR_MODE = 4, CAR_MODE_HEIGHT = 6, CAR_Y_VELOCITY = 8, CAR_BOUNCE = 10,
    CAR_STATE = 0x20, CAR_TIMER = 0x22, CAR_ROLLS = 0x24, CAR_FINAL_ROLL = 0x26,
    CAR_LINKED_ITEM = 0x28, CAR_ITEM = 0x2c, CAR_PRESET = 0x30, CAR_ID = 0x32, CAR_HANDLING = 0x40,
    CAR_SPEED = 0x64, CAR_X = 0x6c, CAR_Z = 0x70, CAR_SURFACE_HINT = 0x78,
    CAR_RANK = 0xaa, CAR_WAYPOINT = 0xae, CAR_CUE = 0xb4,
    CAR_DECK = 0xba, CAR_BYTES = 0xbe, CAR_BASE = 0x8e16da, CAR_STRIDE = 0xe2,
    ROLL_TABLE = 0x903afa, ITEM_DISPATCH = 0x9161e2, DECK_SIZE = 39, ITEM_STATES = 25,
    GAME_RNG = 0x91cd88, GLOBAL_CUE = 0x9202b0, FIELD = 0x8e14b6, RACE_MODE = 0x8e1540,
    MARKER_OWNER = 0x903b1a, MARKER_CLOCK = 0x903b1c, DRIVER_COUNT = 0x8e1422, STANDINGS = 0x8e1efa,
    ORIGINAL_HANDLING = 0x8e1592, PRESET_BYTES = 44,
    ITEM_ROLLING = 22, ITEM_BLINKING = 24,
    PICKUP_TIMER = 0x903b18, PICKUP_BLOCKED = 0x90d72e,
    COURSE_TILE_GRID = 0x8e1fa6, EMPTY_PICKUP_TILE = 0x8e1fca,
    PICKUP_LIMIT = 0x8e1fd2, PICKUP_COUNT = 0x8e1fda, PICKUP_JOURNAL = 0x8e1fdc,
    PICKUP_JOURNAL_SIZE = 256, PICKUP_RECORD_BYTES = 8,
    SHOT_SPRITE = 2, SHOT_SPEED = 8, SHOT_HEADING = 10, SHOT_Y_VELOCITY = 12, SHOT_WAYPOINT = 12, SHOT_TARGET = 12,
    SHOT_X = 16, SHOT_Z = 20, SHOT_Y = 24, SHOT_CLOSEST = 24, SHOT_CUE_CLOCK = 24, SHOT_LIFE = 28,
    SPRITE_KIND = 0, SPRITE_HEIGHT = 6, SPRITE_ART = 8, SPRITE_PROJECTILE = 12,
};

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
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

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static bool pick_item(XtrEffectMemory memory, const uint8_t *car, bool reject_current, XtrItemSelection *result)
{
    result->table = longword(car + CAR_DECK);
    const uint8_t *deck = span(memory, result->table, DECK_SIZE);
    uint8_t *rng = span(memory, GAME_RNG, 4);
    uint32_t seed = longword(rng);
    const uint16_t current = word(car + CAR_ITEM);
    if (reject_current) {
        unsigned i = 0;
        while (i < DECK_SIZE && current == deck[i]) ++i;
        if (i == DECK_SIZE) return false;
    }
    do {
        result->draw = xtr_race_random(&seed, DECK_SIZE);
        result->item = deck[result->draw];
    } while (reject_current && result->item == current);
    set_long(rng, seed);
    return true;
}

static bool item_target(XtrEffectMemory memory, uint16_t item, XtrItemSelection *result)
{
    if (item >= ITEM_STATES) return false;
    result->dispatch = longword(span(memory, ITEM_DISPATCH + 4u * item, 4));
    return result->dispatch != 0;
}

bool xtr_tick_race_item(XtrEffectMemory memory, uint32_t address, bool forced, uint8_t controls,
                        XtrItemSelection *result)
{
    /* Normal driving permits Fire. The forced-motion path uses the same
     * roll and blink clocks but resumes motion without testing Fire. */
    uint8_t *car = span(memory, address, CAR_BYTES);
    const uint16_t state = word(car + CAR_STATE);
    *result = (XtrItemSelection){.state = state};
    if (state != ITEM_BLINKING && state != ITEM_ROLLING) {
        if (!forced && state && !(state & 0x8000u)) {
            result->step = XTR_ITEM_BUTTON;
            if (controls & 0x30u) return item_target(memory, state, result);
        }
        return true;
    }

    result->timer = word(car + CAR_TIMER);
    const uint16_t time = (uint16_t)(result->timer - 1u);
    set_word(car + CAR_TIMER, time);
    if (state == ITEM_BLINKING) {
        result->step = XTR_ITEM_BLINK;
        if (time & 0x8000u) {
            set_word(car + CAR_STATE, 0);
            set_word(car + CAR_ITEM, 0);
            result->step = XTR_ITEM_CLEAR;
        }
        return true;
    }
    result->step = XTR_ITEM_WAIT;
    if (!(time & 0x8000u)) return true;

    if (!pick_item(memory, car, true, result)) return false;
    set_word(car + CAR_ITEM, result->item);
    result->rolls = word(car + CAR_ROLLS);
    car[CAR_CUE] = 9;
    const int32_t index = result->rolls & 0x8000u ? (int32_t)result->rolls - 65536 : result->rolls;
    set_word(car + CAR_TIMER, word(span(memory, ROLL_TABLE + (uint32_t)(2 * index), 2)));
    const uint16_t rolls = (uint16_t)(result->rolls - 1u);
    set_word(car + CAR_ROLLS, rolls);
    result->step = XTR_ITEM_ROLL;
    if (!rolls || result->rolls == 0x8000u) {
        result->step = XTR_ITEM_STAGE;
        set_word(car + CAR_TIMER, 15);
        set_word(car + CAR_FINAL_ROLL, result->item);
    } else if (rolls & 0x8000u) {
        result->step = XTR_ITEM_HELD;
        const uint16_t held = word(car + CAR_FINAL_ROLL);
        set_word(car + CAR_STATE, held);
        set_word(car + CAR_ITEM, held);
        car[CAR_CUE] = 0;
    }
    return true;
}

bool xtr_redraw_race_item(XtrEffectMemory memory, uint32_t address, XtrItemSelection *result)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    *result = (XtrItemSelection){.step = XTR_ITEM_REDRAW};
    if (!pick_item(memory, car, false, result)) return false;
    set_word(car + CAR_STATE, result->item);
    set_word(car + CAR_ITEM, result->item);
    return item_target(memory, result->item, result);
}

static void restore_pickup_tiles(XtrEffectMemory memory, uint16_t count)
{
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *record = span(memory, PICKUP_JOURNAL + PICKUP_RECORD_BYTES * i, PICKUP_RECORD_BYTES);
        set_long(span(memory, longword(record), 4), longword(record + 4));
    }
}

bool xtr_collect_surface_pickup(XtrEffectMemory memory, uint32_t address, uint32_t x, uint32_t z,
                               XtrSurfacePickup *pickup)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    *pickup = (XtrSurfacePickup){.step = XTR_PICKUP_INELIGIBLE};
    if (!word(car + CAR_DRIVER) || word(car + CAR_ITEM) || word(span(memory, PICKUP_BLOCKED, 2))) {
        set_word(car + CAR_SURFACE_HINT, 1);
        return true;
    }

    /* The course map stores longword tiles with the original signed-word
     * row wrap. Coordinates here are the accepted 16.16 car position. */
    const uint16_t row = (uint16_t)((z >> 23) << 8);
    pickup->cell = longword(span(memory, COURSE_TILE_GRID, 4)) +
                   (uint32_t)(signed_word(row) * 2) + (x >> 23) * 4u;
    uint8_t *tile = span(memory, pickup->cell, 4);
    pickup->previous_tile = longword(tile);
    const uint32_t empty_tile = longword(span(memory, EMPTY_PICKUP_TILE, 4));
    if (pickup->previous_tile == empty_tile) {
        pickup->step = XTR_PICKUP_MISSING;
        set_word(car + CAR_SURFACE_HINT, 1);
        return true;
    }

    uint8_t *live_count = span(memory, PICKUP_COUNT, 2);
    uint16_t count = word(live_count);
    const uint16_t limit = word(span(memory, PICKUP_LIMIT, 2));
    if (count > PICKUP_JOURNAL_SIZE || limit > PICKUP_JOURNAL_SIZE) return false;
    if (count >= limit) {
        restore_pickup_tiles(memory, count);
        pickup->restored = count;
        count = 0;
    }
    uint8_t *record = span(memory, PICKUP_JOURNAL + PICKUP_RECORD_BYTES * count, PICKUP_RECORD_BYTES);
    set_word(live_count, (uint16_t)(count + 1u));
    set_long(record, pickup->cell);
    set_long(record + 4, pickup->previous_tile);
    set_long(tile, empty_tile);

    if (!pick_item(memory, car, false, &pickup->selection)) return false;
    set_word(car + CAR_ITEM, pickup->selection.item);
    set_word(car + CAR_STATE, ITEM_ROLLING);
    set_word(car + CAR_TIMER, word(span(memory, PICKUP_TIMER, 2)));
    set_word(car + CAR_ROLLS, 14);
    car[CAR_CUE] = 9;
    set_word(car + CAR_SURFACE_HINT, 1);
    pickup->step = XTR_PICKUP_COLLECTED;
    return true;
}

static void consume_item(uint8_t *car, unsigned item)
{
    set_word(car + CAR_STATE, ITEM_BLINKING);
    set_word(car + CAR_TIMER, 125);
    set_word(car + CAR_ITEM, (uint16_t)(0u - item));
}

static uint16_t scaled_shot_speed(uint16_t speed, bool absolute)
{
    uint16_t scaled = (uint16_t)((speed >> 6) | ((speed & 0x8000u) ? 0xfc00u : 0));
    if (absolute && (scaled & 0x8000u)) scaled = (uint16_t)(0u - scaled);
    return (uint16_t)(scaled + 25u);
}

static uint16_t offset_heading(uint16_t heading, uint16_t offset)
{
    const uint16_t turned = (uint16_t)(heading - offset);
    return turned & 0x8000u ? (uint16_t)(turned + 720u) : turned;
}

bool xtr_fire_item_volley(XtrEffectMemory memory, uint32_t address, unsigned item, XtrItemVolley *volley)
{
    /* The 4-way and wide volleys stop on the first refusal, keeping shots
     * already fired. Item 20 shares the single-shot art but remains held. */
    static const uint16_t quadrant[] = {0, 180, 360, 540};
    static const uint16_t spread[] = {0, 40, 680};
    const bool repeating = item == 20;
    const bool ballistic = item == 19;
    const uint16_t kind = ballistic ? 13 : 7;
    const uint8_t cue = ballistic ? 16 : 13;
    uint8_t *car = span(memory, address, CAR_BYTES);
    *volley = (XtrItemVolley){0};
    if (repeating) {
        const uint32_t field = longword(span(memory, FIELD, 4));
        const uint32_t previous = longword(car + CAR_TIMER);
        volley->field = field;
        volley->last_shot = previous;
        if (((field - previous) ^ 0x80000000u) <= (50u ^ 0x80000000u))
            return true;
        set_long(car + CAR_TIMER, field);
    }
    car[CAR_CUE] = cue;
    *span(memory, GLOBAL_CUE, 1) = cue;
    const unsigned count = repeating ? 1 : item == 7 ? 4 : 3;
    for (unsigned i = 0; i < count; ++i) {
        if (!xtr_launch_projectile_sprite(memory, address, true, &volley->launch)) return false;
        if (volley->launch.full) {
            volley->refused = true;
            return true;
        }
        if (i == 0 && !repeating) consume_item(car, item);
        if (!xtr_allocate_projectile(memory, address, volley->launch.sprite, kind, volley->launch.heading,
                                     &volley->allocation))
            return false;
        volley->completed = volley->launch;
        uint8_t *shot = span(memory, volley->allocation.slot, XTR_PROJECTILE_BYTES);
        uint8_t *sprite = span(memory, volley->launch.sprite, XTR_EFFECT_OBJECT_BYTES);
        set_long(sprite + SPRITE_PROJECTILE, volley->allocation.slot);
        set_word(sprite + SPRITE_KIND, kind);
        set_word(shot + SHOT_LIFE, ballistic ? 30000 : 400);
        set_word(sprite + SPRITE_HEIGHT, ballistic ? 20 : 18);
        set_long(sprite + SPRITE_ART, ballistic ? 0x9053c2 : 0x90756a);
        if (ballistic) {
            volley->shot_speed = scaled_shot_speed(word(car + CAR_SPEED), false);
            set_word(shot + SHOT_Y_VELOCITY, 560);
            set_word(shot + SHOT_Y, 2560);
            set_word(shot + SHOT_SPEED, volley->shot_speed);
        }
        volley->heading_before = volley->launch.heading;
        volley->heading_offset = item == 7 ? quadrant[i] : spread[i];
        const uint16_t turned = (uint16_t)(volley->heading_before - volley->heading_offset);
        volley->wrapped = (turned & 0x8000u) != 0;
        volley->heading_after = offset_heading(volley->heading_before, volley->heading_offset);
        if (volley->heading_offset) set_word(shot + SHOT_HEADING, volley->heading_after);
        ++volley->fired;
    }
    return true;
}

bool xtr_fire_single_item(XtrEffectMemory memory, uint32_t address, unsigned item, XtrSingleItem *result)
{
    /* Per-item initial records from the Fire handlers. Some placed
     * objects hold the owner in their sprite link instead of a slot. */
    static const struct {
        uint16_t life, height, rise;
        uint32_t art;
        uint8_t cue;
        bool forward, car_link, global_cue;
    } types[18] = {
        [1]  = {400,   18,   0, 0x906b52, 15, true,  false, true},
        [2]  = {32000, 18,   0, 0x906b52, 15, true,  false, true},
        [4]  = {30000, 20, 910, 0x90551e, 19, false, true,  true},
        [9]  = {0,      0,   0, 0x9075fa,  5, false, true,  false},
        [12] = {32000,  0,   0, 0x905602,  8, true,  false, true},
        [13] = {30000, 20, 560, 0x9053c2, 16, true,  false, true},
        [15] = {30000, 20, 560, 0x905470, 16, false, false, true},
        [17] = {32000,  0,   0, 0x9076b4,  5, false, false, false},
    };
    if (item >= sizeof types / sizeof *types || !types[item].art) return false;
    *result = (XtrSingleItem){.art = types[item].art};
    if (!xtr_launch_projectile_sprite(memory, address, types[item].forward, &result->launch))
        return false;
    if (result->launch.full) return true;

    uint8_t *car = span(memory, address, CAR_BYTES);
    if (item == 17) set_word(car + CAR_ITEM, 0xffef);
    else consume_item(car, item);
    if (types[item].life &&
        !xtr_allocate_projectile(memory, address, result->launch.sprite, (uint16_t)item,
                                 result->launch.heading, &result->allocation))
        return false;

    car[CAR_CUE] = types[item].cue;
    if (types[item].global_cue)
        *span(memory, GLOBAL_CUE, 1) = types[item].cue;
    uint8_t *sprite = span(memory, result->launch.sprite, XTR_EFFECT_OBJECT_BYTES);
    set_word(sprite + SPRITE_KIND, (uint16_t)item);
    set_long(sprite + SPRITE_PROJECTILE, types[item].car_link ? address : result->allocation.slot);
    set_long(sprite + SPRITE_ART, result->art);
    if (item == 9) return true;

    uint8_t *shot = span(memory, result->allocation.slot, XTR_PROJECTILE_BYTES);
    set_word(sprite + SPRITE_HEIGHT, types[item].height);
    set_word(shot + SHOT_LIFE, types[item].life);
    if (types[item].rise) {
        set_word(shot + SHOT_Y_VELOCITY, types[item].rise);
        set_word(shot + SHOT_Y, 2560);
        result->shot_speed = scaled_shot_speed(word(car + CAR_SPEED), item != 13);
        set_word(shot + SHOT_SPEED, result->shot_speed);
        if (item != 13)
            set_word(shot + SHOT_HEADING, offset_heading(result->launch.heading, 360));
    }
    result->race_mode = word(span(memory, RACE_MODE, 2));
    if (item == 2 || item == 12) {
        /* The closest approach starts at -1, not the sentinel used
         * after crossing the first waypoint. */
        set_long(shot + SHOT_CLOSEST, UINT32_MAX);
        if (result->race_mode & 0x8000u) {
            uint8_t *seed = span(memory, GAME_RNG, 4);
            uint32_t state = longword(seed);
            result->draw_range = (uint16_t)(word(span(memory, 0x8e1f9e, 2)) - 1u);
            result->waypoint = xtr_race_random(&state, result->draw_range);
            set_long(seed, state);
        } else {
            result->waypoint = word(car + CAR_WAYPOINT);
        }
        set_word(shot + SHOT_WAYPOINT, result->waypoint);
    }
    if (item == 1 || item == 2) {
        result->speed = word(car + CAR_SPEED);
        if (result->race_mode & 0x8000u)
            set_word(car + CAR_SPEED, (uint16_t)(result->speed - 3040u));
    }
    if (item == 17) {
        set_word(car + CAR_STATE, 18);
        set_long(car + CAR_TIMER, longword(span(memory, FIELD, 4)));
        set_long(car + CAR_LINKED_ITEM, result->allocation.slot);
    }
    return true;
}

static uint16_t read_item_angle(void *context, int32_t offset)
{
    const XtrEffectMemory *memory = context;
    return word(span(*memory, memory->angles + (uint32_t)offset, 2));
}

static int32_t half_projectile_delta(uint32_t delta)
{
    const int32_t word_delta = signed_word((uint16_t)(delta >> 16));
    return word_delta >= 0 ? word_delta / 2 : (word_delta - 1) / 2;
}

static bool choose_homing_target(XtrEffectMemory memory, uint32_t address, const uint8_t *car,
                                 XtrHomingItem *item)
{
    /* In a ranked race aim at the car immediately ahead, or second
     * place if already leading. Arena play chooses the nearest other
     * car in slot order, retaining the earlier car on an exact tie. */
    if (!(item->race_mode & 0x8000u)) {
        const uint16_t rank = word(car + CAR_RANK);
        const int32_t index = rank == 1 ? 1 : signed_word((uint16_t)(rank - 2u));
        const uint16_t id = word(span(memory, STANDINGS + (uint32_t)(4 * index), 2));
        const uint16_t offset = (uint16_t)(CAR_STRIDE * (uint16_t)(id - 1u));
        item->target = CAR_BASE + (uint32_t)signed_word(offset);
        return true;
    }
    const unsigned count = word(span(memory, DRIVER_COUNT, 2));
    if (!count || count > 8) return false;
    item->nearest_squared = 0x3fffffffu;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t candidate = CAR_BASE + i * CAR_STRIDE;
        if (candidate == address) continue;
        const uint8_t *other = span(memory, candidate, CAR_BYTES);
        const int32_t x = signed_word((uint16_t)((longword(other + CAR_X) - item->launch.x) >> 16));
        const int32_t z = signed_word((uint16_t)((longword(other + CAR_Z) - item->launch.z) >> 16));
        item->last_x_squared = (uint32_t)(x * x);
        const uint32_t distance = item->last_x_squared + (uint32_t)(z * z);
        if ((distance ^ 0x80000000u) < (item->nearest_squared ^ 0x80000000u)) {
            item->nearest_squared = distance;
            item->target = candidate;
        }
    }
    return item->target != 0;
}

bool xtr_fire_homing_item(XtrEffectMemory memory, uint32_t address, XtrHomingItem *item)
{
    *item = (XtrHomingItem){0};
    if (!xtr_launch_projectile_sprite(memory, address, true, &item->launch)) return false;
    if (item->launch.full) return true;
    uint8_t *car = span(memory, address, CAR_BYTES);
    consume_item(car, 3);
    if (!xtr_allocate_projectile(memory, address, item->launch.sprite, 3, item->launch.heading, &item->allocation))
        return false;
    uint8_t *shot = span(memory, item->allocation.slot, XTR_PROJECTILE_BYTES);
    uint8_t *sprite = span(memory, item->launch.sprite, XTR_EFFECT_OBJECT_BYTES);
    set_long(sprite + SPRITE_PROJECTILE, item->allocation.slot);
    car[CAR_CUE] = 15;
    *span(memory, GLOBAL_CUE, 1) = 15;
    set_word(sprite + SPRITE_KIND, 3);
    set_word(sprite + SPRITE_HEIGHT, 18);
    set_long(sprite + SPRITE_ART, 0x906b52);
    set_word(shot + SHOT_LIFE, 700);
    set_word(shot + SHOT_CUE_CLOCK, 20000);
    item->race_mode = word(span(memory, RACE_MODE, 2));
    if (!choose_homing_target(memory, address, car, item)) return false;
    const uint8_t *target = span(memory, item->target, CAR_BYTES);
    item->dx = longword(target + CAR_X) - longword(shot + SHOT_X);
    item->dz = longword(target + CAR_Z) - longword(shot + SHOT_Z);
    item->half_x = half_projectile_delta(item->dx);
    item->half_z = half_projectile_delta(item->dz);
    item->heading = xtr_bearing_with_lookup(item->half_x, item->half_z, read_item_angle, &memory, &item->lookup);
    set_long(shot + SHOT_TARGET, item->target);
    set_word(shot + SHOT_HEADING, item->heading);
    item->speed = word(car + CAR_SPEED);
    if (item->race_mode & 0x8000u)
        set_word(car + CAR_SPEED, (uint16_t)(item->speed - 3040u));
    return true;
}

static bool detonate_planted_item(XtrEffectMemory memory, uint32_t address, uint16_t launch_kind,
                                 bool manual, XtrPlantedItem *item)
{
    /* Both triggers place the same center and four diagonal contacts.
     * Only manual Fire requests a fresh sprite boundary and a car cue. */
    static const int16_t x_offsets[] = {0, 22, 22, -22, -22};
    static const int16_t z_offsets[] = {0, 22, -22, -22, 22};
    uint8_t *car = span(memory, address, CAR_BYTES);
    item->triggered = true;
    item->slot = longword(car + CAR_LINKED_ITEM);
    const uint32_t sprite = longword(span(memory, item->slot + SHOT_SPRITE, 4));
    if (!xtr_release_primary_projectile(memory, item->slot, sprite, manual, &item->release))
        return false;
    if (manual) {
        set_word(car + CAR_STATE, 0);
        set_word(car + CAR_ITEM, 0);
    }
    for (unsigned i = 0; i < sizeof x_offsets / sizeof *x_offsets; ++i) {
        const uint16_t x = (uint16_t)((item->release.position >> 16) + x_offsets[i]);
        const uint16_t z = (uint16_t)((uint16_t)item->release.position + z_offsets[i]);
        const uint32_t position = (uint32_t)x << 16 | z;
        if (!xtr_park_projectile(memory, address, position, i ? 26 : 25, launch_kind,
                                  &item->launch, &item->allocation))
            return false;
        if (item->launch.full) {
            item->refused = true;
            return true;
        }
        item->completed = item->launch;
        ++item->placed;
        if (!i) {
            if (manual) car[CAR_CUE] = 20;
            *span(memory, GLOBAL_CUE, 1) = 20;
        }
    }
    return true;
}

bool xtr_tick_planted_item(XtrEffectMemory memory, uint32_t address, uint16_t launch_kind, XtrPlantedItem *item)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    *item = (XtrPlantedItem){.previous = longword(car + CAR_TIMER), .field = longword(span(memory, FIELD, 4))};
    set_long(car + CAR_TIMER, item->previous + 1u);
    if (item->previous + 1u == item->field) return true;
    return detonate_planted_item(memory, address, launch_kind, true, item);
}

bool xtr_clear_recovery_item(XtrEffectMemory memory, uint32_t address, uint16_t launch_kind, XtrRecoveryItem *item)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    *item = (XtrRecoveryItem){.item = word(car + CAR_ITEM)};
    set_word(car + CAR_ITEM, 0);
    set_word(car + CAR_STATE, 0);
    switch (item->item) {
    case 0xffef: return detonate_planted_item(memory, address, launch_kind, false, &item->explosion);
    case 0xfff2: set_word(span(memory, MARKER_OWNER, 2), UINT16_MAX); break;
    case 0xfffa: case 0xfffb:
        item->handling_offset = (uint32_t)word(car + CAR_PRESET) * PRESET_BYTES;
        item->handling = word(span(memory, ORIGINAL_HANDLING + item->handling_offset, 2));
        set_word(car + CAR_HANDLING, item->handling);
        break;
    default: break;
    }
    return true;
}

bool xtr_start_timed_item(XtrEffectMemory memory, uint32_t address, uint32_t sprite,
                          uint16_t heading, unsigned item, XtrTimedItem *effect)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    set_word(car + CAR_ITEM, (uint16_t)(0u - item));
    if (!xtr_allocate_projectile(memory, address, sprite, (uint16_t)item, heading, &effect->allocation))
        return false;
    uint8_t *shot = span(memory, effect->allocation.slot, XTR_PROJECTILE_BYTES);
    car[CAR_CUE] = item == 6 ? 17 : 18;
    set_word(shot + SHOT_LIFE, item == 5 ? 350 : item == 6 ? 250 : 400);
    if (item != 8) set_word(car + CAR_HANDLING, 5);
    set_word(car + CAR_STATE, item == 5 ? 23 : item == 6 ? 21 : 20);
    if (item == 6) {
        effect->speed = (word(car + CAR_SPEED) & 0x8000u) ? 0xec00 : 0x1400;
        set_word(car + CAR_SPEED, effect->speed);
    } else {
        effect->field = longword(span(memory, FIELD, 4));
        set_long(car + CAR_TIMER, effect->field - (item == 8 ? 20u : 0u));
    }
    return true;
}

static void set_jump_motion(uint8_t *car)
{
    set_word(car + CAR_MODE, 12);
    set_word(car + CAR_MODE_HEIGHT, 0);
    set_word(car + CAR_Y_VELOCITY, 660);
    set_word(car + CAR_BOUNCE, 0);
}

void xtr_start_item_jump(XtrEffectMemory memory, uint32_t address)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    set_word(car + CAR_STATE, 0);
    set_word(car + CAR_ITEM, 0);
    set_jump_motion(car);
}

XtrItemMotion xtr_tick_item_jump(XtrEffectMemory memory, uint32_t address)
{
    uint8_t *car = span(memory, address, CAR_BYTES);
    const uint32_t field = longword(span(memory, FIELD, 4));
    const uint32_t previous = longword(car + CAR_TIMER);
    set_long(car + CAR_TIMER, previous + 1u);
    XtrItemMotion motion = {.field = field, .previous = previous};
    if (previous + 1u != field) {
        set_long(car + CAR_TIMER, field);
        motion.step = XTR_ITEM_MOTION_KEEP_DELTA;
        if (word(car + CAR_MODE) != 12) {
            set_jump_motion(car);
            motion.step = XTR_ITEM_MOTION_RESET;
        }
    }
    return motion;
}

uint16_t xtr_start_held_marker(XtrEffectMemory memory, uint32_t address)
{
    /* $91603e replaces the current timed marker owner, even when that
     * owner is the same car. The old HUD state is cleared first. */
    uint8_t *car = span(memory, address, CAR_BYTES);
    uint8_t *owner = span(memory, MARKER_OWNER, 2);
    const uint16_t before = word(owner);
    if (!(before & 0x8000u)) {
        const uint16_t offset = (uint16_t)(CAR_STRIDE * before);
        const int32_t index = offset & 0x8000u ? (int32_t)offset - 65536 : offset;
        uint8_t *old = span(memory, CAR_BASE + (uint32_t)index, CAR_BYTES);
        set_word(old + CAR_ITEM, 0);
        set_word(old + CAR_STATE, 0);
    }
    car[CAR_CUE] = 18;
    set_word(span(memory, MARKER_CLOCK, 2), 500);
    set_word(owner, word(car + CAR_ID));
    set_word(car + CAR_STATE, 21);
    set_word(car + CAR_ITEM, 0xfff2);
    return before;
}
