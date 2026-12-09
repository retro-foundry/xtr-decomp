#include "race_item_contact.h"
#include "race_projectile_pool.h"
#include "race_random.h"

enum {
    HIT_TABLE = 0x9149aa, SPRITE_TYPES = 27,
    KIND = 0, X = 2, Z = 4, HEIGHT = 6, ART = 8,
    CAR_HEIGHT = 0x78, CAR_CLEARANCE = 0x80,
    LINK = 12, SHOT_OWNER = 30, SHOT_ARMING = 34, SHOT_LAST = 0x903558,
    CAR_MODE = 4, CAR_SPIN_POSITION = 6, CAR_EFFECT = 0x20, CAR_ITEM = 0x2c, CAR_ID = 0x32,
    CAR_CUE = 0xb4, CAR_HIT_STREAK = 0xd0, CAR_HITS = 0xe0,
    RACE_MODE = 0x8e1540, TARGET_HITS = 0x90fa18, GLOBAL_CUE = 0x9202b0, GAME_RNG = 0x91cd88,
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

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static void set_low_distance(XtrPrimaryContact *contact, uint16_t value)
{
    contact->distance = (contact->distance & 0xffff0000u) | value;
}

static uint16_t axis_distance(uint16_t position, uint16_t origin, XtrPrimaryContact *contact, uint16_t limit)
{
    const uint16_t delta = (uint16_t)(position - origin);
    const bool negative = (delta & 0x8000u) != 0;
    const uint16_t magnitude = negative ? (uint16_t)(0u - delta) : delta;
    contact->extend = negative || position < origin;
    contact->flags = XTR_CONTACT_COMPARE;
    contact->flags_left = magnitude;
    contact->flags_right = limit;
    set_low_distance(contact, magnitude);
    return magnitude;
}

static bool height_overlaps(XtrPrimaryContact *contact, const uint8_t *sprite, const uint8_t *art,
                            const uint8_t *car)
{
    const uint16_t art_height = word(art + 2);
    const uint16_t top = (uint16_t)(word(sprite + HEIGHT) + art_height);
    const uint16_t origin = word(car + CAR_HEIGHT);
    const uint16_t delta = (uint16_t)(top - origin);
    contact->extend = top < origin;
    if (!delta) return true;
    if (delta & 0x8000u) {
        contact->flags_left = (uint16_t)(0u - delta - art_height);
        contact->flags_right = 2;
    } else {
        contact->flags_left = (uint16_t)(delta - word(car + CAR_CLEARANCE));
        contact->flags_right = 0xfff0;
    }
    const uint16_t clearance = (uint16_t)(contact->flags_left + contact->flags_right);
    contact->flags = XTR_CONTACT_SUM;
    contact->extend = (unsigned)contact->flags_left + contact->flags_right > UINT16_MAX;
    set_low_distance(contact, clearance);
    return (clearance & 0x8000u) != 0;
}

bool xtr_scan_primary_contact(XtrEffectMemory memory, XtrPrimaryProbe probe, uint32_t car_address,
                              bool advance, XtrPrimaryContact *contact)
{
    const uint8_t *car = memory.memory(memory.context, car_address, CAR_CLEARANCE + 2);
    const uint32_t end = XTR_PRIMARY_CONTACT_BASE + XTR_PRIMARY_SPRITES * XTR_EFFECT_OBJECT_BYTES;
    for (;;) {
        if (advance) {
            contact->sprite += XTR_EFFECT_OBJECT_BYTES;
            if (--contact->remaining == UINT16_MAX)
                return true;
            advance = false;
        }
        if (contact->sprite < XTR_PRIMARY_CONTACT_BASE || contact->sprite >= end)
            return false;
        const uint8_t *sprite = memory.memory(memory.context, contact->sprite, XTR_EFFECT_OBJECT_BYTES);
        const uint16_t x = word(sprite + X);
        if (!x) {
            contact->sprite += XTR_EFFECT_OBJECT_BYTES;
            continue;
        }
        advance = true;
        const uint16_t dx = axis_distance(x, probe.x, contact, probe.axis_limit);
        if (signed_word(dx) > signed_word(probe.axis_limit)) continue;
        contact->distance = (uint32_t)dx * dx;
        contact->x_squared = (uint32_t)signed_word((uint16_t)contact->distance);
        const uint16_t dz = axis_distance(word(sprite + Z), probe.z, contact, probe.axis_limit);
        if (signed_word(dz) > signed_word(probe.axis_limit)) continue;

        contact->art = longword(sprite + ART);
        const uint8_t *art = memory.memory(memory.context, contact->art, 4);
        const uint16_t half_width = word(art) >> 1;
        const uint16_t radius = (uint16_t)((half_width < 8 ? 8 : half_width) - 1u + probe.reach);
        contact->radius_squared = (uint32_t)radius * radius;
        contact->distance = (uint32_t)dz * dz;
        const uint32_t sum = (uint32_t)(uint16_t)contact->distance + (uint16_t)contact->x_squared;
        contact->extend = sum > UINT16_MAX;
        set_low_distance(contact, (uint16_t)sum);
        contact->flags = XTR_CONTACT_COMPARE;
        contact->flags_left = (uint16_t)sum;
        contact->flags_right = (uint16_t)contact->radius_squared;
        if (signed_word(contact->flags_left) >= signed_word(contact->flags_right)) continue;
        if (!height_overlaps(contact, sprite, art, car)) continue;

        const uint16_t kind = word(sprite + KIND);
        if (kind >= SPRITE_TYPES) return false;
        contact->handler = longword(memory.memory(memory.context, HIT_TABLE + 4u * kind, 4));
        contact->flags = XTR_CONTACT_WORD;
        contact->flags_left = kind;
        set_low_distance(contact, kind);
        return contact->handler != 0;
    }
}

void xtr_begin_item_hit(XtrEffectMemory memory, uint32_t car_address, uint32_t sprite_address,
                        XtrItemHitKind kind, XtrItemHit *hit)
{
    const uint8_t *sprite = span(memory, sprite_address, XTR_EFFECT_OBJECT_BYTES);
    *hit = (XtrItemHit){0};
    if (kind == XTR_HIT_GROUNDED) {
        hit->arming = word(sprite + HEIGHT);
        hit->declined = hit->arming != 0;
        return;
    }
    if (kind == XTR_HIT_CAR_LINK) {
        hit->owner = longword(sprite + LINK);
        hit->same_owner = car_address == hit->owner;
    } else {
        hit->projectile = longword(sprite + LINK);
        uint8_t *shot = span(memory, hit->projectile, XTR_PROJECTILE_BYTES);
        hit->owner = longword(shot + SHOT_OWNER);
        hit->same_owner = car_address == hit->owner;
        hit->arming = word(shot + SHOT_ARMING);
        hit->declined = hit->same_owner && !(hit->arming & 0x8000u);
        if (hit->declined) return;
        if (kind == XTR_HIT_PLANTED) {
            uint8_t *owner = span(memory, hit->owner, CAR_ITEM + 2);
            set_word(owner + CAR_EFFECT, 0);
            set_word(owner + CAR_ITEM, 0);
        }
        uint8_t *counter = span(memory, SHOT_LAST, 2);
        set_word(shot + KIND, 0);
        hit->projectile_last = word(counter);
        set_word(counter, (uint16_t)(hit->projectile_last - 1u));
    }
    hit->race_mode = word(span(memory, RACE_MODE, 2));
    if (!(hit->race_mode & 0x8000u)) {
        hit->credit = XTR_CREDIT_REGULAR_RACE;
        return;
    }
    const uint8_t *car = span(memory, car_address, CAR_ID + 2);
    if (word(car + CAR_ITEM) == 0xfffbu) {
        hit->credit = XTR_CREDIT_PROTECTED;
        return;
    }
    if (hit->same_owner) {
        hit->credit = XTR_CREDIT_SELF;
        return;
    }
    hit->victim = word(car + CAR_ID);
    hit->victim_counter = hit->owner + CAR_HIT_STREAK + (uint32_t)signed_word(hit->victim);
    uint8_t *hits = span(memory, hit->victim_counter, 1);
    if (*hits == 99) {
        hit->credit = XTR_CREDIT_CAP;
        return;
    }
    ++*hits;
    uint8_t *total = span(memory, hit->owner + CAR_HITS, 2);
    hit->total = (uint16_t)(word(total) + 1u);
    set_word(total, hit->total);
    hit->target = word(span(memory, TARGET_HITS, 2));
    hit->credit = hit->total == hit->target ? XTR_CREDIT_WIN :
                  (uint16_t)(hit->total + 1u) == hit->target ? XTR_CREDIT_MATCH_POINT : XTR_CREDIT_AWARDED;
}

void xtr_undo_item_credit(XtrEffectMemory memory, const XtrItemHit *hit)
{
    --*span(memory, hit->victim_counter, 1);
    set_word(span(memory, hit->owner + CAR_HITS, 2), (uint16_t)(hit->total - 1u));
}

bool xtr_apply_grounded_item_hit(XtrEffectMemory memory, uint32_t address)
{
    *span(memory, GLOBAL_CUE, 1) = 10;
    uint8_t *car = span(memory, address, CAR_CUE + 1);
    car[CAR_CUE] = 10;
    if (word(car + CAR_ITEM) == 0xfffbu) return false;
    set_word(car + CAR_MODE, 11);
    uint8_t *rng = span(memory, GAME_RNG, 4);
    uint32_t seed = longword(rng);
    const uint16_t angle = xtr_race_random(&seed, 480);
    set_long(rng, seed);
    set_long(car + CAR_SPIN_POSITION, 0xb400u + 32u * angle);
    return true;
}
