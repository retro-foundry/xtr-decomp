#include "race_hit_step.h"
#include "race_arena.h"
#include "race_item_contact.h"
#include "race_projectile_pool.h"
#include "race_ram.h"
#include "race_sfx.h"
#include "race_vehicle_contact.h"
#include "race_weapon_step.h"

static uint32_t pop(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint32_t ret = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
    return ret;
}

/* A shield suppresses the forced spin but keeps the caller's comparison. */
static void spin_boundary(XtrCallbackState *f, bool spin)
{
    if (spin) {
        f->d[2] = f->d[0];
        f->d[4] = xtr_ram_word_index((uint16_t)f->d[4]);
        f->d[5] = xtr_ram_word_index((uint16_t)f->d[5]);
        f->x = 0;
        xtr_callback_test(f, 32, f->d[0]);
    } else {
        xtr_callback_compare(f, 16, 0xfffb, 0xfffb);
    }
}

XtrTrackContactResult xtr_hit_scan_props(XtrCallbackState *f, XtrEffectMemory m, unsigned *glances)
{
    XtrTrackContact scan = {
        .probe_x = f->d[2], .probe_z = f->d[3], .axis_limit = f->d[4], .distance = f->d[5],
        .radius_squared = f->d[6], .art = f->a[0], .object = f->a[1], .definition = f->a[2],
        .reach = f->a[3], .x_squared = f->a[5], .remaining = (uint16_t)f->d[7], .condition = xtr_callback_flags(f),
    };
    const XtrTrackScanEntry where = f->pc == XTR_HIT_PROP_SCAN ? XTR_TRACK_SCAN_START : XTR_TRACK_SCAN_RESUME;
    const XtrTrackContactResult result = xtr_scan_track_contact(m, f->a[4], f->d[0], f->d[1], where, &scan);
    f->d[2] = scan.probe_x;
    f->d[3] = scan.probe_z;
    f->d[4] = scan.axis_limit;
    f->d[5] = scan.distance;
    f->d[6] = scan.radius_squared;
    xtr_callback_word(&f->d[7], scan.remaining);
    f->a[0] = scan.art;
    f->a[1] = scan.object;
    f->a[2] = scan.definition;
    f->a[3] = scan.reach;
    f->a[5] = scan.x_squared;
    xtr_callback_set_flags(f, scan.condition);
    if (glances) *glances = scan.glances;
    if (result == XTR_TRACK_UNDERSIDE_CRASH) f->pc = pop(f, m);
    else f->pc = result == XTR_TRACK_OBJECT_CONTACT ? XTR_HIT_PROP_RESPONSE : XTR_HIT_PRIMARY_BEGIN;
    return result;
}

bool xtr_hit_prop_response(XtrCallbackState *f, XtrEffectMemory m, XtrTrackResponseKind *observed)
{
    const XtrTrackResponse r = xtr_track_response(m, f->a[1], f->a[2], f->a[4]);
    if (observed) *observed = r.kind;
    if (r.kind != XTR_TRACK_VALUE) xtr_callback_word(&f->d[2], r.type);
    switch (r.kind) {
    case XTR_TRACK_VALUE: case XTR_TRACK_PUSH: {
        f->pc = XTR_HIT_PROP_RESUME;
        if (!r.driver) {
            xtr_callback_test(f, 16, r.driver);
            return true;
        }
        if (r.kind == XTR_TRACK_PUSH) {
            bool extend;
            if (!xtr_push_track_sprite(m, f->a[1], f->a[2], f->a[4], &extend)) return false;
            f->x = extend;
            xtr_callback_test(f, 8, 10);
            return true;
        }
        xtr_collect_track_value(m, f->a[4], r.value);
        const uint32_t x = f->d[0], scratch = f->d[2], object = f->a[1], x_squared = f->a[5];
        f->d[5] = r.value;
        if (!xtr_projectile_action(f, m, XTR_PROJECTILE_TRACK_DEBRIS)) return false;
        f->d[0] = x;
        f->d[2] = scratch;
        f->a[1] = object;
        f->a[5] = x_squared;
        return true;
    }
    case XTR_TRACK_FADE:
        if (!xtr_projectile_action(f, m, XTR_PROJECTILE_TRACK_FADE)) return false;
        f->pc = XTR_PROJECTILE_WRECK;
        return true;
    case XTR_TRACK_SPIN:
        if (!xtr_projectile_action(f, m, XTR_PROJECTILE_TRACK_DEBRIS)) return false;
        spin_boundary(f, xtr_spin_from_track_hit(m, f->a[4]));
        f->pc = XTR_HIT_CONTACT_END;
        return true;
    case XTR_TRACK_SOLID: {
        if (f->a[6] & 0x80000000u) {
            xtr_callback_test(f, 32, f->a[6]);
            f->pc = XTR_VEHICLE_RESTORE;
            return true;
        }
        const XtrTrackRebound bounce = xtr_rebound_from_track(m, f->a[4]);
        f->d[0] = bounce.x;
        f->d[1] = bounce.z;
        f->d[2] = bounce.final_z;
        f->d[3] = bounce.final_x;
        xtr_callback_word(&f->d[4], bounce.speed_step);
        xtr_callback_word(&f->d[5], bounce.heading);
        xtr_callback_word(&f->d[6], bounce.drift_step);
        f->a[0] = m.vectors;
        f->a[6] = UINT32_MAX;
        xtr_callback_sum(f, 32, bounce.final_z_origin, bounce.final_z, true);
        f->pc = XTR_VEHICLE_SWEEP;
        return true;
    }
    default: return false;
    }
}

bool xtr_hit_scan_primary(XtrCallbackState *f, XtrEffectMemory m)
{
    if (f->pc == XTR_HIT_PRIMARY_BEGIN) {
        const uint16_t count = xtr_ram_read16(m, 0x9047e4);
        xtr_callback_word(&f->d[7], count);
        xtr_callback_test(f, 16, count);
        if (count & 0x8000u) {
            f->pc = XTR_HIT_CONTACT_END;
            return true;
        }
    }
    const bool resumed = f->pc == XTR_HIT_PRIMARY_RESUME;
    const XtrPrimaryProbe probe = {(uint16_t)f->d[2], (uint16_t)f->d[3], (uint16_t)f->d[4], (uint16_t)f->a[3]};
    XtrPrimaryContact c = {
        .sprite = resumed ? f->a[1] : XTR_PRIMARY_CONTACT_BASE, .art = f->a[2], .x_squared = f->a[5],
        .distance = f->d[5], .radius_squared = f->d[6], .remaining = (uint16_t)f->d[7], .extend = f->x != 0,
    };
    if (!xtr_scan_primary_contact(m, probe, f->a[4], resumed, &c)) return false;
    f->a[1] = c.sprite;
    f->a[2] = c.art;
    f->a[5] = c.x_squared;
    f->d[5] = c.distance;
    f->d[6] = c.radius_squared;
    xtr_callback_word(&f->d[7], c.remaining);
    f->x = c.extend;
    switch (c.flags) {
    case XTR_CONTACT_WORD: xtr_callback_test(f, 16, c.flags_left); break;
    case XTR_CONTACT_COMPARE: xtr_callback_compare(f, 16, c.flags_left, c.flags_right); break;
    case XTR_CONTACT_SUM: xtr_callback_sum(f, 16, c.flags_left, c.flags_right, false); break;
    case XTR_CONTACT_UNCHANGED: break;
    }
    f->pc = c.handler ? c.handler : XTR_HIT_CONTACT_END;
    return true;
}

bool xtr_hit_raise_debris(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrEffectSpawn spawn;
    uint16_t speed;
    if (!xtr_raise_primary_debris(m, f->a[1], f->a[4], &spawn, &speed)) return false;
    f->a[1] = spawn.controller;
    f->a[5] = spawn.sprite;
    xtr_callback_word(&f->d[2], (uint16_t)((speed >> 4) | ((speed & 0x8000u) ? 0xf000u : 0u)));
    f->x = (speed & 8u) != 0;
    xtr_callback_test(f, 16, 0);
    return true;
}

bool xtr_hit_clear_notice(XtrCallbackState *f, XtrEffectMemory m)
{
    if (!xtr_clear_race_notice_strip(m, (uint16_t)f->d[7])) return false;
    f->x = 0;
    xtr_callback_test(f, 32, 0);
    return true;
}

bool xtr_hit_update_edge(XtrCallbackState *f, XtrEffectMemory m)
{
    XtrRaceEdges edge;
    if (!xtr_update_race_edge_markers(m, (uint16_t)f->d[4], &edge)) return false;
    f->a[1] = edge.first;
    f->a[2] = edge.second;
    f->a[5] = edge.marker_cursor;
    f->d[0] = edge.stride;
    xtr_callback_word(&f->d[1], edge.offset);
    xtr_callback_word(&f->d[4], edge.marker_word);
    xtr_callback_word(&f->d[7], UINT16_MAX);
    f->x = edge.extend;
    xtr_callback_test(f, 8, edge.marker_word);
    return true;
}

bool xtr_hit_finish_arena(XtrCallbackState *f, XtrEffectMemory m, bool *finished)
{
    XtrArenaFinish result;
    if (!xtr_finish_arena(m, &result)) return false;
    *finished = result.finished;
    if (result.finished) f->x = result.extend;
    xtr_callback_test(f, 16, result.previous_state);
    return true;
}

void xtr_hit_queue_notice(XtrCallbackState *f, XtrEffectMemory m)
{
    if (xtr_queue_race_notice(m)) xtr_callback_test(f, 32, 0);
    else f->z = 1; /* Disabled BTST changes only Z. */
}

static XtrHitResult settle_arena_hit(XtrCallbackState *f, XtrEffectMemory m, const XtrArenaAward *award,
                                    uint32_t finish_return, const XtrHitHooks *hooks)
{
    switch (award->credit) {
    case XTR_CREDIT_REGULAR_RACE: xtr_callback_test(f, 16, award->race_mode); return XTR_HIT_OK;
    case XTR_CREDIT_PROTECTED: xtr_callback_compare(f, 16, 0xfffb, 0xfffb); return XTR_HIT_OK;
    case XTR_CREDIT_SELF: xtr_callback_compare(f, 32, award->owner, award->owner); return XTR_HIT_OK;
    case XTR_CREDIT_CAP:
        xtr_callback_word(&f->d[2], award->victim);
        xtr_callback_compare(f, 8, 99, 99);
        return XTR_HIT_OK;
    default: break;
    }
    f->d[2] = ((uint32_t)award->victim << 16) | award->total;
    xtr_callback_sum(f, 16, (uint16_t)(award->total - 1u), 1, false);
    xtr_callback_compare(f, 16, award->total, award->target);
    if (award->credit == XTR_CREDIT_WIN) {
        f->d[2] = ((uint32_t)award->total << 16) | award->victim;
        xtr_callback_test(f, 32, f->d[2]);
        if (!hooks || !hooks->phase) return XTR_HIT_INVALID;
        if (!hooks->phase(hooks->context, f, XTR_HIT_ARENA_FINISH, finish_return)) return XTR_HIT_HANDOFF;
        if (!f->z) {
            xtr_undo_arena_hit(m, award);
            xtr_callback_sum(f, 16, award->total, 1, true);
        }
    } else {
        const uint32_t next = xtr_callback_sum(f, 16, award->total, 1, false);
        xtr_callback_word(&f->d[2], (uint16_t)next);
        xtr_callback_compare(f, 16, f->d[2], award->target);
        if (award->credit == XTR_CREDIT_MATCH_POINT) {
            if (hooks && hooks->notice) hooks->notice(hooks->context, f, m);
            else xtr_hit_queue_notice(f, m);
        }
    }
    return XTR_HIT_OK;
}

XtrHitResult xtr_hit_airborne_credit(XtrCallbackState *f, XtrEffectMemory m, const XtrHitHooks *hooks)
{
    const bool self_higher = f->pc == XTR_HIT_SELF_CREDIT;
    const uint32_t owner = f->a[self_higher ? 4 : 1], victim = f->a[self_higher ? 1 : 4];
    const XtrArenaAward award = xtr_award_arena_hit(m, owner, victim);
    const XtrHitResult result = settle_arena_hit(f, m, &award, self_higher ? 0x913f9a : 0x913e84, hooks);
    if (result == XTR_HIT_OK) f->pc = self_higher ? XTR_PEER_NEXT : pop(f, m);
    return result;
}

typedef struct { XtrItemHitKind kind; uint32_t finish_return; } ItemHitRoute;

static ItemHitRoute item_route(uint32_t entry)
{
    switch (entry) {
    case 0x914666: return (ItemHitRoute){XTR_HIT_BURST, 0x9146e8};
    case 0x914702: return (ItemHitRoute){XTR_HIT_SHORT_BURST, 0x914784};
    case 0x91479e: return (ItemHitRoute){XTR_HIT_GROUNDED, 0};
    case 0x9147e8: return (ItemHitRoute){XTR_HIT_CAR_LINK, 0x914850};
    case 0x91486a: return (ItemHitRoute){XTR_HIT_BURST, 0x9148ec};
    case 0x914906: return (ItemHitRoute){XTR_HIT_PLANTED, 0x914990};
    default: return (ItemHitRoute){XTR_HIT_BURST, 0};
    }
}

XtrHitResult xtr_hit_primary_response(XtrCallbackState *f, XtrEffectMemory m, const XtrHitHooks *hooks)
{
    const ItemHitRoute route = item_route(f->pc);
    XtrItemHit hit;
    xtr_begin_item_hit(m, f->a[4], f->a[1], route.kind, &hit);
    f->pc = XTR_HIT_CONTACT_END;
    if (route.kind == XTR_HIT_GROUNDED) {
        if (hit.declined) {
            xtr_callback_test(f, 16, hit.arming);
            f->pc = XTR_HIT_PRIMARY_RESUME;
            return XTR_HIT_OK;
        }
        if (!xtr_hit_raise_debris(f, m)) return XTR_HIT_INVALID;
        spin_boundary(f, xtr_apply_grounded_item_hit(m, f->a[4]));
        return XTR_HIT_OK;
    }
    f->a[5] = hit.owner;
    if (route.kind != XTR_HIT_CAR_LINK) {
        f->a[2] = hit.projectile;
        if (hit.declined) {
            xtr_callback_test(f, 16, hit.arming);
            f->pc = XTR_HIT_PRIMARY_RESUME;
            return XTR_HIT_OK;
        }
        xtr_callback_sum(f, 16, hit.projectile_last, 1, true);
    }
    const XtrHitResult result = settle_arena_hit(f, m, &hit.award, route.finish_return, hooks);
    if (result != XTR_HIT_OK) return result;
    const uint32_t effect = route.kind == XTR_HIT_SHORT_BURST ? XTR_PROJECTILE_SHORT_BURST : XTR_PROJECTILE_BURST;
    if (!xtr_projectile_spawn(f, m, effect) || !xtr_projectile_wreck(f, m)) return XTR_HIT_INVALID;
    f->pc = XTR_HIT_CONTACT_END;
    return XTR_HIT_OK;
}
