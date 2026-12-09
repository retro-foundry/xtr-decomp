#include "competition_flow.h"
#include "cup_flow.h"
#include "cup_grid.h"
#include "menu_race.h"
#include "menu_callback.h"
#include "season_flow.h"
#include "single_opponents.h"

#include <string.h>

enum {
    PREFERENCES = XTR_SEASON_SETTINGS, ROSTER = XTR_SEASON_ROSTER, DRIVER_BYTES = XTR_SEASON_DRIVER_BYTES,
    GRID = 0x883d9c, TUNING = 0x883c3c, PRESETS = 0x882e7c, TUNING_BYTES = 44,
    CUP_TABLE = 0x87e614, CUP_HEADER = 0x22, COURSE_BYTES = 0x24, SINGLE_COURSES = 0x88096c,
    ROUND = XTR_SEASON_ROUND, ROUNDS_LEFT = XTR_SEASON_ROUNDS_LEFT, OPENING_GRID = XTR_SEASON_OPENING_RACE,
    COURSE = XTR_PREVIEW_COURSE, CANCELLED = XTR_PREVIEW_CANCELLED,
    PREVIEW = 0x870708, GARAGE = 0x87156a, RESULTS = 0x8729b2, AWARD = 0x8734e0,
    ELIMINATION = 0x873b4c, BONUS_INTRO = 0x873c68, RUN_RACE = 0x8740d6, REVERSE_GRID = 0x886402,
};

static uint32_t driver_record(uint16_t seat)
{
    return ROSTER + (uint32_t)seat * DRIVER_BYTES;
}

static XtrCupScore driver_score(XtrMenuMemory m, uint32_t at)
{
    return (XtrCupScore){
        xtr_menu_read16(m, at) != 0, xtr_menu_read16(m, at + 4) != 0, xtr_menu_read8(m, at + 0x19) != 0,
        xtr_menu_read16(m, at + 6), xtr_menu_read32(m, at + 8),
    };
}

static void assign_preset(XtrMenuMemory m, uint16_t seat, uint32_t preset)
{
    const XtrCupDriverCopy copy = xtr_cup_driver_copy(seat, xtr_menu_read8(m, preset));
    memmove(m.span(m.context, TUNING + copy.target_offset, TUNING_BYTES),
            m.span(m.context, PRESETS + copy.source_offset, TUNING_BYTES), TUNING_BYTES);
}

/* $8861f8: human slots keep their chosen tuning. */
static void assign_cup_opponents(XtrCallbackState *f, XtrMenuMemory m, XtrCompetitionTrace *trace)
{
    for (uint16_t i = 0; i < XTR_CUP_FIELD_SIZE; ++i) {
        const uint32_t at = driver_record(i);
        if (xtr_menu_read16(m, at)) continue;
        const uint16_t seat = xtr_menu_read16(m, at + 2);
        assign_preset(m, seat, CUP_TABLE + xtr_cup_variant_offset(
            (uint16_t)f->d[0], (uint16_t)f->d[1], (uint16_t)f->d[2], seat));
        if (trace) ++trace->presets;
    }
}

static bool reverse_grid(XtrCallbackState *f, XtrMenuMemory m, XtrCompetitionTrace *trace)
{
    const unsigned count = (unsigned)(uint16_t)f->d[0] + (uint16_t)f->d[1] + (uint16_t)f->d[2];
    uint16_t order[XTR_CUP_FIELD_SIZE];
    if (count > XTR_CUP_FIELD_SIZE) return false;
    for (unsigned i = 0; i < count; ++i) order[i] = xtr_menu_read16(m, GRID + 2 * i);
    xtr_reverse_grid(order, count);
    for (unsigned i = 0; i < count; ++i) xtr_menu_write16(m, GRID + 2 * i, order[i]);
    if (trace) ++trace->grid_reversals;
    return true;
}

/* $87309a: stable podium order. The signed points comparison stays in
 * cup_grid.c, and both Cup and Season publish the same pointer list. */
static void rank_points(XtrMenuMemory m, XtrCompetitionTrace *trace)
{
    XtrCupPlace order[XTR_CUP_FIELD_SIZE];
    for (uint16_t i = 0; i < XTR_CUP_FIELD_SIZE; ++i) {
        const uint32_t driver = driver_record(i);
        order[i] = (XtrCupPlace){driver, xtr_menu_read16(m, driver + 6)};
    }
    xtr_sort_cup_points(order, XTR_CUP_FIELD_SIZE);
    for (unsigned i = 0; i < XTR_CUP_FIELD_SIZE; ++i) xtr_menu_write32(m, 0x878314 + 4 * i, order[i].driver);
    if (trace) ++trace->podium_orders;
}

/* $873042: export scoring to the live FrontEnd records. */
static void score_round(XtrCallbackState *f, XtrMenuMemory m)
{
    enum { POINTS = 0x878334, ADJUSTMENTS = 0x878344 };
    for (unsigned i = 0; i < XTR_CUP_FIELD_SIZE; ++i) {
        const uint16_t seat = xtr_menu_read16(m, GRID + 2 * i);
        const uint32_t driver = driver_record(seat);
        XtrCupScore score = driver_score(m, driver);
        const uint16_t points = xtr_menu_read16(m, POINTS + 2 * i);
        const uint32_t adjustment = xtr_menu_read32(m, ADJUSTMENTS + 4 * i);
        if (xtr_cup_score(&score, i, points, adjustment)) {
            xtr_menu_write16(m, driver + 6, score.points);
            xtr_menu_write32(m, driver + 8, score.rank_adjustment);
            f->d[0] = adjustment;
        } else {
            xtr_callback_word(&f->d[0], seat);
        }
        if (i) xtr_menu_write8(m, driver + 0x19, 0xff);
        f->a[2] = driver;
        f->d[1] = (uint32_t)seat * DRIVER_BYTES;
    }
    f->a[0] = GRID + 2 * XTR_CUP_FIELD_SIZE;
    f->a[1] = ROSTER;
    f->a[3] = POINTS;
    f->a[4] = ADJUSTMENTS;
    f->d[5] = 1;
    f->d[6] = XTR_CUP_FIELD_SIZE;
    f->d[7] = 0xffff;
    xtr_callback_test(f, 32, 1);
}

static uint32_t signed_offset(uint16_t word)
{
    return (word & 0x8000u) ? 0xffff0000u | word : word;
}

static void load_cup(XtrCallbackState *f, XtrMenuMemory m)
{
    f->d[0] = xtr_cup_record_offset(xtr_menu_read16(m, PREFERENCES + 0x64));
    f->a[0] = CUP_TABLE + signed_offset((uint16_t)f->d[0]);
    f->a[1] = f->a[0] + CUP_HEADER;
    xtr_menu_write16(m, XTR_SEASON_LEGS_LEFT, 0);
    xtr_menu_write16(m, ROUNDS_LEFT, xtr_menu_read16(m, f->a[0] + 0x20));
    xtr_menu_write32(m, XTR_SEASON_COURSE_LIST, f->a[1]);
    xtr_menu_write32(m, COURSE, f->a[1]);
    xtr_callback_test(f, 32, f->a[1]);
}

static void cue_cup_round(XtrCallbackState *f, XtrMenuMemory m)
{
    f->a[0] = PREFERENCES;
    xtr_callback_word(&f->d[0], xtr_menu_read16(m, PREFERENCES + 0x64));
    xtr_callback_word(&f->d[1], xtr_menu_read16(m, ROUND));
    xtr_callback_word(&f->d[2], xtr_menu_read16(m, PREFERENCES + 2));
    xtr_menu_call_then(f, m, 0x8861f8, 0x873a50);
}

static void advance_cup(XtrCallbackState *f, XtrMenuMemory m)
{
    XtrCupCursor cursor = {xtr_menu_read32(m, COURSE), xtr_menu_read16(m, ROUNDS_LEFT), xtr_menu_read16(m, ROUND)};
    const bool another = xtr_cup_advance(&cursor);
    xtr_menu_write16(m, ROUNDS_LEFT, cursor.remaining);
    if (!another) {
        xtr_menu_call_then(f, m, AWARD, 0x873b4a);
    } else {
        xtr_menu_write32(m, COURSE, cursor.course);
        xtr_menu_write16(m, ROUND, cursor.round);
        cue_cup_round(f, m);
    }
}

static void cup_intro(XtrCallbackState *f, XtrMenuMemory m)
{
    f->a[0] = xtr_menu_read32(m, COURSE);
    const uint16_t kind = xtr_menu_read16(m, f->a[0] + 0x20);
    const uint16_t preset = xtr_menu_read16(m, PREFERENCES + 2);
    const bool unrestricted = xtr_menu_read8(m, PREFERENCES + 0x68) != 0;
    XtrCupScore roster[XTR_CUP_FIELD_SIZE] = {0};
    if (kind == 1 && preset && !unrestricted)
        for (uint16_t i = 0; i < XTR_CUP_FIELD_SIZE; ++i) roster[i] = driver_score(m, driver_record(i));
    switch (xtr_cup_intro(kind, preset, unrestricted, roster)) {
    case XTR_CUP_PREVIEW: xtr_menu_call_then(f, m, PREVIEW, 0x873a9c); break;
    case XTR_CUP_BONUS_INTRO: xtr_menu_call_then(f, m, BONUS_INTRO, 0x873a98); break;
    case XTR_CUP_SKIP_COURSE: advance_cup(f, m); break;
    }
}

static void set_cup_grid(XtrCallbackState *f, XtrMenuMemory m)
{
    if (xtr_menu_read8(m, OPENING_GRID)) {
        xtr_menu_call_then(f, m, RUN_RACE, 0x873ad6);
    } else {
        /* The original menu seed routine keeps A0. */
        for (unsigned i = 0; i < 3; ++i) xtr_callback_word(&f->d[i], xtr_menu_read16(m, f->a[0] + 0xa + 2 * i));
        xtr_menu_call_then(f, m, REVERSE_GRID, 0x873ad2);
    }
}

static void finish_cup_round(XtrCallbackState *f, XtrMenuMemory m)
{
    f->a[0] = PREFERENCES;
    const uint16_t kind = xtr_menu_read16(m, xtr_menu_read32(m, COURSE) + 0x20);
    const bool unrestricted = xtr_menu_read8(m, PREFERENCES + 0x68) != 0;
    bool humans[XTR_CUP_QUALIFYING_PLACES] = {0};
    if (!unrestricted && kind != 1)
        for (unsigned i = 0; i < XTR_CUP_QUALIFYING_PLACES; ++i)
            humans[i] = xtr_menu_read16(m, driver_record(xtr_menu_read16(m, GRID + 2 * i))) != 0;
    if (xtr_cup_qualified(kind, unrestricted, humans)) advance_cup(f, m);
    else xtr_menu_call_then(f, m, ELIMINATION, 0x873b28);
}

static XtrCourseName course_name(XtrMenuMemory m, uint32_t entry)
{
    XtrCourseName name = {0};
    memcpy(name.title, m.span(m.context, entry, XTR_COURSE_NAME_BYTES), XTR_COURSE_NAME_BYTES);
    return name;
}

/* $885f62: use the matching Cup opponent set when the selected course
 * appears in one. Otherwise use the Single Race defaults. */
static XtrCompetitionFault assign_single_opponents(XtrCallbackState *f, XtrMenuMemory m)
{
    const bool linked = (uint8_t)f->d[2] != 0;
    const uint16_t preset = (uint16_t)f->d[1];
    XtrCupSchedule cups[XTR_SCHEDULE_CUPS] = {0};
    XtrCourseName name = {0};
    if (!linked) {
        name = course_name(m, SINGLE_COURSES + (uint32_t)(uint16_t)f->d[0] * COURSE_BYTES);
        for (uint16_t cup = 0; cup < XTR_SCHEDULE_CUPS; ++cup) {
            const uint32_t entry = CUP_TABLE + xtr_cup_record_offset(cup);
            cups[cup].count = xtr_menu_read16(m, entry + 0x20);
            if (cups[cup].count > XTR_CUP_MAX_ROUNDS) return (XtrCompetitionFault){"invalid XTR Cup round count", entry};
            for (unsigned round = 0; round < cups[cup].count; ++round)
                cups[cup].course[round] = course_name(m, entry + CUP_HEADER + round * COURSE_BYTES);
        }
    }
    const XtrSingleOpponentSet pick = xtr_single_opponent_set(&name, cups, linked);
    for (uint16_t i = 0; i < XTR_CUP_FIELD_SIZE; ++i) {
        const uint32_t driver = driver_record(i);
        if (xtr_menu_read16(m, driver)) continue;
        const uint16_t seat = xtr_menu_read16(m, driver + 2);
        const uint32_t source = pick.from_cup
            ? CUP_TABLE + xtr_cup_variant_offset(pick.cup, pick.round, preset, seat)
            : 0x8844de + xtr_single_default_variant_offset(preset, seat);
        assign_preset(m, seat, source);
    }
    f->d[0] = f->d[1] = XTR_CUP_FIELD_SIZE;
    xtr_callback_compare(f, 32, XTR_CUP_FIELD_SIZE, XTR_CUP_FIELD_SIZE);
    return (XtrCompetitionFault){0};
}

static void load_season(XtrCallbackState *f, XtrMenuMemory m)
{
    xtr_load_season_schedule(m);
    f->a[1] = xtr_menu_read32(m, XTR_SEASON_COURSE_LIST);
    f->a[0] = f->a[1] - CUP_HEADER;
    f->a[2] = xtr_menu_read32(m, XTR_SEASON_LEG_LIST);
    f->d[0] = xtr_cup_record_offset(xtr_menu_read16(m, XTR_SEASON_CUP));
    xtr_callback_test(f, 32, f->a[1]);
}

static void season_after_round(XtrCallbackState *f, XtrMenuMemory m, bool bonus, bool skipped)
{
    const XtrSeasonAfterRound next = xtr_consume_season_round(m, bonus, skipped);
    if (next.progress == XTR_SEASON_END) {
        if (bonus) xtr_menu_return(f, m);
        else {
            xtr_menu_write8(m, XTR_SEASON_FINAL_STANDINGS, 0xff);
            xtr_menu_call_then(f, m, RESULTS, 0x873e2c);
        }
    } else if (next.garage) {
        /* Counters do not advance through the garage's field loop. */
        xtr_menu_call_then(f, m, GARAGE, next.progress == XTR_SEASON_NEXT_CUP ? 0x873dde : 0x873dba);
    } else {
        xtr_advance_season(m, next.progress);
        f->pc = bonus ? 0x873ea2 : 0x873d38;
    }
}

static void season_course(XtrCallbackState *f, XtrMenuMemory m, bool bonus)
{
    xtr_season_tune_opponents(m, xtr_menu_read16(m, PREFERENCES + 0x62),
                              xtr_menu_read16(m, XTR_SEASON_LEG), xtr_menu_read16(m, ROUND));
    const bool is_bonus = xtr_menu_read16(m, xtr_menu_read32(m, COURSE) + 0x20) == 1;
    if (is_bonus != bonus) season_after_round(f, m, bonus, true);
    else xtr_menu_call_then(f, m, PREVIEW, bonus ? 0x873ed0 : 0x873d66);
}

static void season_after_preview(XtrCallbackState *f, XtrMenuMemory m, bool bonus)
{
    if (xtr_menu_read8(m, CANCELLED)) xtr_menu_return(f, m);
    else if (!bonus && !xtr_menu_read8(m, OPENING_GRID)) {
        for (unsigned i = 0; i < 3; ++i) f->d[i] = xtr_menu_read16(m, PREFERENCES + 0xa + 2 * i);
        xtr_menu_call_then(f, m, REVERSE_GRID, 0x873d90);
    } else {
        xtr_menu_call_then(f, m, RUN_RACE, bonus ? 0x873ede : 0x873d94);
    }
}

XtrCompetitionFault xtr_run_competition(XtrCallbackState *f, XtrMenuMemory m,
                                        XtrCompetitionTrace *trace, bool *awaiting_confirm_release)
{
    XtrCompetitionFault fault;
    switch (f->pc) {
    case 0x8861f8: assign_cup_opponents(f, m, trace); xtr_menu_return(f, m); break;
    case REVERSE_GRID:
        if (!reverse_grid(f, m, trace)) return (XtrCompetitionFault){"invalid XTR competition grid size", REVERSE_GRID};
        xtr_menu_return(f, m);
        break;
    case 0x87309a: rank_points(m, trace); xtr_menu_return(f, m); break;
    case 0x873042: score_round(f, m); xtr_menu_return(f, m); break;
    case 0x87394a: load_cup(f, m); xtr_menu_return(f, m); break;
    case 0x873a2a:
        xtr_menu_write8(m, OPENING_GRID, 0xff);
        xtr_menu_write16(m, ROUND, 0);
        cue_cup_round(f, m);
        break;
    case 0x873a50: cup_intro(f, m); break;
    case 0x873a98: xtr_menu_call_then(f, m, PREVIEW, 0x873a9c); break;
    case 0x873a9c:
        switch (xtr_cup_after_preview(xtr_menu_read8(m, CANCELLED) != 0, xtr_menu_read8(m, PREFERENCES + 0x4a) != 0)) {
        case XTR_CUP_CANCEL: xtr_menu_return(f, m); break;
        case XTR_CUP_START: f->a[0] = PREFERENCES; set_cup_grid(f, m); break;
        case XTR_CUP_RESEED: f->a[0] = PREFERENCES; xtr_menu_call_then(f, m, 0x86d278, 0x873ab8); break;
        }
        break;
    case 0x873ab8: set_cup_grid(f, m); break;
    case 0x873ad2: xtr_menu_call_then(f, m, RUN_RACE, 0x873ad6); break;
    case 0x873ad6:
        xtr_menu_write8(m, OPENING_GRID, 0);
        if (xtr_menu_read8(m, CANCELLED)) xtr_menu_return(f, m);
        else xtr_menu_call_then(f, m, RESULTS, 0x873ae8);
        break;
    case 0x873ae8: finish_cup_round(f, m); break;
    case 0x873b28: case 0x873b4a: xtr_menu_return(f, m); break;
    case 0x885f62:
        fault = assign_single_opponents(f, m);
        if (fault.reason) return fault;
        xtr_menu_return(f, m);
        break;
    case 0x873f54:
        f->a[0] = PREFERENCES;
        xtr_callback_word(&f->d[0], xtr_menu_read16(m, ROUND));
        xtr_callback_word(&f->d[1], xtr_menu_read16(m, PREFERENCES + 2));
        f->d[2] = (f->d[2] & 0xffffff00u) | xtr_menu_read8(m, PREFERENCES + 0x4a);
        fault = assign_single_opponents(f, m);
        if (fault.reason) return fault;
        xtr_menu_call_then(f, m, RUN_RACE, 0x873f70);
        break;
    case 0x873f92: xtr_menu_call_then(f, m, RUN_RACE, 0x873f96); break;
    case 0x873f70: case 0x873f96:
        if (xtr_menu_read8(m, CANCELLED)) xtr_menu_return(f, m);
        else xtr_menu_call_then(f, m, RESULTS, f->pc == 0x873f96 ? 0x873fa2 : 0x873f7c);
        break;
    case 0x873f7c: case 0x873fa2:
        /* Keep the Results confirmation from becoming a picker press. */
        *awaiting_confirm_release |= (xtr_menu_read32(m, 0x878b32) & 16u) != 0;
        f->a[1] = xtr_reopen_course_picker(m, f->pc == 0x873fa2);
        xtr_callback_test(f, 32, f->a[1]);
        xtr_menu_return(f, m);
        break;
    case 0x873984: load_season(f, m); xtr_menu_return(f, m); break;
    case 0x8862fa:
        xtr_season_tune_opponents(m, (uint16_t)f->d[0], (uint16_t)f->d[1], (uint16_t)f->d[2]);
        xtr_menu_return(f, m);
        break;
    case 0x873d1c:
        xtr_begin_season(m, false);
        /* fall through */
    case 0x873d38: season_course(f, m, false); break;
    case 0x873d66: season_after_preview(f, m, false); break;
    case 0x873d90: xtr_menu_call_then(f, m, RUN_RACE, 0x873d94); break;
    case 0x873d94:
        xtr_menu_write8(m, OPENING_GRID, 0);
        if (xtr_menu_read8(m, CANCELLED)) xtr_menu_return(f, m);
        else xtr_menu_call_then(f, m, RESULTS, 0x873da8);
        break;
    case 0x873da8: season_after_round(f, m, false, false); break;
    case 0x873dba: case 0x873dde:
        xtr_advance_season(m, f->pc == 0x873dde ? XTR_SEASON_NEXT_CUP : XTR_SEASON_NEXT_COURSE);
        f->pc = 0x873d38;
        break;
    case 0x873e2c:
        if (!xtr_menu_read8(m, PREFERENCES + 0x68)) rank_points(m, trace);
        if (xtr_season_eligible_award(m)) xtr_menu_call_then(f, m, AWARD, 0x873e56);
        else xtr_menu_return(f, m);
        break;
    case 0x873e56:
        if (xtr_season_eligible_bonus(m)) xtr_menu_call_then(f, m, BONUS_INTRO, 0x873e84);
        else xtr_menu_return(f, m);
        break;
    case 0x873e84: xtr_menu_call_then(f, m, GARAGE, 0x873e88); break;
    case 0x873e88: xtr_menu_call_then(f, m, 0x873e8e, 0x873e8c); break;
    case 0x873e8c: xtr_menu_return(f, m); break;
    case 0x873e8e:
        xtr_begin_season(m, true);
        /* fall through */
    case 0x873ea2: season_course(f, m, true); break;
    case 0x873ed0: season_after_preview(f, m, true); break;
    case 0x873ede:
        if (xtr_menu_read8(m, CANCELLED)) xtr_menu_return(f, m);
        else xtr_menu_call_then(f, m, RESULTS, 0x873eea);
        break;
    case 0x873eea: season_after_round(f, m, true, false); break;
    default: return (XtrCompetitionFault){"unknown XTR competition entry", f->pc};
    }
    return (XtrCompetitionFault){0};
}
