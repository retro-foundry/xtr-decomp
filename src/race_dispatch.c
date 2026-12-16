#include "race_dispatch.h"
#include "race_car_tick.h"
#include "race_driving.h"
#include "race_export.h"
#include "race_match_control.h"
#include "race_ram.h"
#include "race_random.h"
#include "race_recovery_update.h"
#include "race_session.h"
#include "race_weapon_step.h"

static XtrRaceDispatchResult resume(XtrRaceContinuation next)
{
    return (XtrRaceDispatchResult){next, {0}};
}

static XtrRaceDispatchResult failed(const char *reason, uint32_t address)
{
    return (XtrRaceDispatchResult){XTR_RACE_CONTINUE, {reason, address}};
}

static XtrRaceDispatchResult checked(XtrRaceContinuation next, XtrEffectFault fault)
{
    return (XtrRaceDispatchResult){next, fault};
}

static void draw_random(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t range = (uint16_t)f->d[0];
    uint32_t seed = xtr_ram_read32(m, 0x91cd88);
    f->d[0] = xtr_race_random(&seed, range);
    xtr_ram_write32(m, 0x91cd88, seed);
    xtr_callback_test(f, 32, f->d[0]);
    f->x = range != 1; /* The final shift discards the top bit of (range - 1). */
}

void xtr_race_draw_effect_slot(XtrCallbackState *f, XtrEffectMemory m)
{
    const uint16_t slots = 12;
    uint32_t seed = xtr_ram_read32(m, 0x91cd8c);
    const uint16_t index = xtr_race_random(&seed, slots);
    xtr_ram_write32(m, 0x91cd8c, seed);
    const uint16_t effect = xtr_ram_read16(m, 0x902358 + index * 2u);
    xtr_ram_write16(m, 0x902356, effect);
    xtr_callback_word(&f->d[0], effect);
    f->d[3] = ((uint32_t)(uint16_t)(seed * slots) << 16) | index;
    xtr_callback_word(&f->d[6], 0);
    xtr_callback_word(&f->d[7], slots);
    xtr_callback_test(f, 16, effect);
    f->x = 1;
}

static XtrRaceDispatchResult car_result(XtrCallbackState *f, XtrCarTickStatus status)
{
    switch (status) {
    case XTR_CAR_TICK_OK: return resume(XTR_RACE_CONTINUE);
    case XTR_CAR_TICK_BAD_ROSTER: return failed("invalid XTR car roster", f->pc);
    case XTR_CAR_TICK_BAD_DRIVER: return failed("invalid XTR driver index", f->pc);
    case XTR_CAR_TICK_BAD_MOTION: return failed("invalid XTR car motion phase", f->pc);
    case XTR_CAR_TICK_BAD_NOTICE: return failed("invalid XTR wrong-way notice slot", f->pc);
    case XTR_CAR_TICK_BAD_VIEW: return failed("invalid XTR extra view", f->pc);
    default: return failed("invalid XTR car entry", f->pc);
    }
}

static XtrRaceDispatchResult driving_result(XtrCallbackState *f, XtrDrivingStatus status)
{
    switch (status) {
    case XTR_DRIVING_OK: return resume(XTR_RACE_CONTINUE);
    case XTR_DRIVING_BAD_SPRAY: return failed("invalid XTR surface particle bank", XTR_DRIVE_SPRAY);
    case XTR_DRIVING_BAD_PICKUP: return failed("invalid XTR pickup journal", XTR_DRIVE_PICKUP);
    case XTR_DRIVING_BAD_MATERIAL: return failed("invalid XTR surface effect", XTR_DRIVE_GROUND);
    default: return failed("invalid XTR driving entry", f->pc);
    }
}

XtrRaceDispatchResult xtr_race_dispatch(const XtrRaceDispatch *r)
{
    XtrCallbackState *f = r->frame;
    const uint32_t entry = f->pc;
    void *const ctx = r->context;
    switch (entry) {
    case XTR_MATCH_CLOCK:
        xtr_match_tick_clock(f, r->effects(ctx));
        return resume(XTR_RACE_CONTINUE);
    case XTR_MATCH_COUNTDOWN:
        if (!xtr_match_tick_countdown(f, r->effects(ctx), r->call))
            return failed("invalid XTR countdown phase", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case 0x91dbf6:
        return checked(XTR_RACE_POP_PACKED, xtr_effect_tick_palette(f, r->effects(ctx), r->palette));
    case XTR_EFFECT_DUST_FIELD:
        return checked(XTR_RACE_CONTINUE, xtr_effect_tick_dust(f, r->effects(ctx)));
    case XTR_EFFECT_PROJECTILE_FIELD:
        return checked(XTR_RACE_CONTINUE, xtr_effect_tick_projectiles(f, r->effects(ctx)));
    case XTR_EFFECT_PROJECTILE_EXPIRE:
        return checked(XTR_RACE_CONTINUE, xtr_effect_expire_projectile(f, r->effects(ctx)));
    case XTR_PROJECTILE_BURST: case XTR_PROJECTILE_SHORT_BURST: case XTR_PROJECTILE_TRACK_BURST:
    case XTR_PROJECTILE_REAR: case XTR_PROJECTILE_FORWARD: case XTR_PROJECTILE_ALLOCATE:
    case XTR_PROJECTILE_MARK_BOUNDARY: case XTR_PROJECTILE_WRECK:
    case XTR_PROJECTILE_TRACK_DEBRIS: case XTR_PROJECTILE_TRACK_FADE:
        if (!xtr_projectile_action(f, r->effects(ctx), entry))
            return failed("invalid XTR projectile or effect list", f->pc);
        return resume(XTR_RACE_POP_PACKED);
    case 0x914f88:
        if (!xtr_drive_emit_trail(f, r->effects(ctx)))
            return failed("invalid XTR car trail list", f->pc);
        return resume(XTR_RACE_POP_PACKED);
    case XTR_DRIVE_ITEM: case 0x916246:
        if (!xtr_drive_select_item(f, r->effects(ctx), entry == 0x916246))
            return failed("invalid XTR item selection", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case 0x9161be:
        if (!xtr_drive_redraw_item(f, r->effects(ctx)))
            return failed("invalid XTR redraw item", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case XTR_WEAPON_VOLLEY: case XTR_WEAPON_SPREAD: case XTR_WEAPON_BALLISTIC: case XTR_WEAPON_REPEAT:
    case XTR_WEAPON_HOMING: case XTR_WEAPON_PLANTED:
    case XTR_WEAPON_SHIELD: case XTR_WEAPON_BOOST: case XTR_WEAPON_CAMOUFLAGE:
    case XTR_WEAPON_JUMP: case XTR_WEAPON_JUMP_TICK: case XTR_WEAPON_STEERING_MARKER:
    case 0x91597a: case 0x915ae6: case 0x9156e6: case 0x915b86:
    case 0x915bc0: case 0x91576a: case 0x9158f6: case 0x915df8:
        if (!xtr_weapon_step(f, r->effects(ctx), entry))
            return failed("invalid XTR weapon state", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case XTR_HIT_PROP_SCAN: case XTR_HIT_PROP_RESUME: {
        unsigned glances;
        XtrRaceContactTrace *t = r->contacts;
        const XtrTrackContactResult result = xtr_hit_scan_props(f, r->effects(ctx), t ? &glances : 0);
        if (t) {
            t->underside_crashes += result == XTR_TRACK_UNDERSIDE_CRASH;
            t->glances += glances;
        }
        return resume(XTR_RACE_CONTINUE);
    }
    case XTR_HIT_PROP_RESPONSE: {
        XtrTrackResponseKind kind;
        if (!xtr_hit_prop_response(f, r->effects(ctx), r->contacts ? &kind : 0))
            return failed("invalid XTR course object response", f->pc);
        if (r->contacts) ++r->contacts->props[kind];
        return resume(XTR_RACE_CONTINUE);
    }
    case XTR_HIT_PRIMARY_BEGIN: case XTR_HIT_PRIMARY_SCAN: case XTR_HIT_PRIMARY_RESUME:
        if (!xtr_hit_scan_primary(f, r->effects(ctx)))
            return failed("invalid XTR primary contact list", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case 0x914666: case 0x914702: case 0x91479e: case 0x9147e8: case 0x91486a: case 0x914906:
        if (xtr_hit_primary_response(f, r->effects(ctx), &r->hit) != XTR_HIT_OK)
            return failed("invalid XTR primary item response", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case XTR_HIT_PRIMARY_DEBRIS:
        if (!xtr_hit_raise_debris(f, r->effects(ctx)))
            return failed("invalid XTR primary debris list", f->pc);
        return resume(XTR_RACE_POP_PACKED);
    case 0x91fd88:
        r->hit.notice(r->hit.context, f, r->effects(ctx));
        return resume(XTR_RACE_POP_PACKED);
    case XTR_HIT_ARENA_FINISH: {
        bool completed;
        if (!xtr_hit_finish_arena(f, r->effects(ctx), &completed))
            return failed("invalid XTR arena finish layout", f->pc);
        if (completed && r->progress) ++r->progress->standings;
        return resume(XTR_RACE_POP_PACKED);
    }
    case XTR_HIT_PEER_CREDIT: case XTR_HIT_SELF_CREDIT:
        if (xtr_hit_airborne_credit(f, r->effects(ctx), &r->hit) != XTR_HIT_OK)
            return failed("invalid XTR arena collision credit", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case 0x91cb38:
        if (!xtr_hit_clear_notice(f, r->effects(ctx)))
            return failed("invalid XTR notice strip", f->pc);
        return resume(XTR_RACE_POP_PACKED);
    case 0x91b634:
        if (!xtr_hit_update_edge(f, r->effects(ctx)))
            return failed("invalid XTR race edge markers", f->pc);
        return resume(XTR_RACE_POP_PACKED);
    case XTR_CAR_FIELD_BEGIN: case XTR_CAR_DRIVER_BEGIN: case XTR_CAR_DRIVER_END:
    case XTR_CAR_FIELD_END: case XTR_CAR_FIELD_PROGRESS: case XTR_CAR_VIEW_TICK:
    case XTR_DRIVE_MOTION: case XTR_CAR_FLIGHT: case XTR_CAR_LAND_BOUNCE:
    case XTR_CAR_SPIN_TICK: case XTR_CAR_MODE_CLEAR: case XTR_CAR_WRONG_WAY:
        return car_result(f, xtr_car_tick(f, r->effects(ctx)));
    case XTR_MATCH_READ_CONTROLLERS:
        xtr_match_read_ports(f, r->effects(ctx), r->ports, *r->awaiting_release);
        return resume(XTR_RACE_CONTINUE);
    case XTR_RECOVERY_LIFT: case XTR_RECOVERY_WAIT_PHASE: case XTR_RECOVERY_DELAY_PHASE:
    case XTR_RECOVERY_BEGIN: case XTR_RECOVERY_TRAVEL: case XTR_RECOVERY_DROP: case XTR_RECOVERY_HAZARD:
        if (!xtr_car_recovery_step(f, r->effects(ctx)))
            return failed("invalid XTR return-to-track state", f->pc);
        return resume(XTR_RACE_CONTINUE);
    case XTR_WEAPON_CLEAR_RECOVERY:
        if (!xtr_weapon_clear_recovery(f, r->effects(ctx)))
            return failed("invalid XTR recovery item state", f->pc);
        return resume(XTR_RACE_POP_PACKED);
    case XTR_DRIVE_ACCELERATE: case XTR_DRIVE_BRAKE: case XTR_DRIVE_STEER_LEFT: case XTR_DRIVE_STEER_RIGHT:
    case XTR_DRIVE_ACCELERATE_LEFT: case XTR_DRIVE_ACCELERATE_RIGHT:
    case XTR_DRIVE_BRAKE_LEFT: case XTR_DRIVE_BRAKE_RIGHT:
    case XTR_DRIVE_HEADING: case XTR_DRIVE_BOOST: case XTR_DRIVE_SURFACE:
    case XTR_DRIVE_SPRAY: case XTR_DRIVE_GROUND: case XTR_DRIVE_PICKUP:
        return driving_result(f, xtr_drive_car_step(f, r->effects(ctx)));
    case 0x913548:
        xtr_race_drivers_update(r->effects(ctx), f->d[6], r->drivers);
        return resume(XTR_RACE_POP_PACKED);
    case XTR_RENDER_SNAPSHOT: case XTR_RENDER_VIEWPORTS: {
        const XtrEffectMemory m = r->render_memory(ctx);
        const char *error = entry == XTR_RENDER_SNAPSHOT ? xtr_render_snapshot(f, m) :
            xtr_render_viewports(r->renderer, f, m, r->trace_renderer);
        return error ? failed(error, f->pc) : resume(XTR_RACE_CONTINUE);
    }
    case XTR_VEHICLE_PROPOSE: case XTR_VEHICLE_CONTACT: case XTR_VEHICLE_ACCEPT:
    case XTR_VEHICLE_SWEEP: case XTR_WALL_NEXT: case XTR_WALL_TEST:
    case XTR_WALL_HIT: case XTR_WALL_END: case XTR_PEER_TEST: case XTR_PEER_NEXT:
    case XTR_PEER_RISING: case XTR_PEER_FALLING: case XTR_PEER_HIGHER:
    case XTR_PEER_LEVEL: case XTR_PEER_IMPULSE: case XTR_VEHICLE_QUIET: case XTR_VEHICLE_RESTORE: {
        const XtrVehicleContact v = {r->effects(ctx), f, r->call, r->contacts ? &r->contacts->vehicle : 0};
        if (entry == XTR_PEER_TEST) xtr_vehicle_scan_peers(&v);
        else if (entry == XTR_WALL_NEXT) xtr_vehicle_scan_walls(&v);
        else xtr_vehicle_contact_step(&v);
        return resume(XTR_RACE_CONTINUE);
    }
    case 0x91cd50:
        draw_random(f, r->effects(ctx));
        return resume(XTR_RACE_POP_ALIGNED);
    case XTR_HIT_CONTACT_END:
        f->a[0] = r->effects(ctx).vectors;
        return resume(XTR_RACE_POP_ALIGNED);
    case 0x91758a: case 0x917a04: {
        const XtrRaceProgress p = {r->effects(ctx), f, r->call, r->progress};
        if (entry == 0x917a04) {
            xtr_race_progress_standings(&p, false);
            f->a[6] = 0xdff000;
        } else {
            switch (xtr_race_progress_update(&p)) {
            case XTR_PROGRESS_PUBLISHED: f->a[6] = 0xdff000; break;
            case XTR_PROGRESS_WAIT: break;
            case XTR_PROGRESS_BAD_ARENA: return failed("invalid XTR arena standings", 0x8e16da);
            }
        }
        return resume(XTR_RACE_POP_PACKED);
    }
    case XTR_RACE_EXPORT_RESULTS: {
        unsigned deferred = 0;
        if (!xtr_publish_race_results(r->effects(ctx), &deferred))
            return failed("invalid XTR results roster", f->pc);
        r->record_export(ctx, deferred);
        return resume(XTR_RACE_POP_PACKED);
    }
    default:
        return resume(XTR_RACE_NOT_HANDLED);
    }
}
