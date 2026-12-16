#include "race_progress.h"
#include "race_arena.h"
#include "race_checkpoints.h"
#include "race_ram.h"
#include "race_results.h"
#include "lap_record.h"

enum {
    CARS = 0x8e16da, CAR_STRIDE = 0xe2, CAR_COUNT = 0x8e1422, MODE = 0x8e1540,
    INTERVAL = 0x8e1536, GATE_COUNT = 0x8e1f9e, GATES = 0x8e1fb6, LAP_LIMIT = 0x8e1522,
    RACE_BEST = 0x8e1520, LAST_LAP = 0x90fa16, FINISHERS = 0x90fa0c, SOUND_CUE = 0x9202b0,
    NOTICE_PLAYER = 0x90fa08, NOTICE_TIME = 0x90fa0a, FOREFRONT_FIELD = 0x8e14b6,
    RESULT_STATE = 0x90fa10, RESULT_DELAY = 0x90fa0e, RESULT_START = 0x90fa12,
    ACTIVE_NOTICES = 0x90f9a8, FIRST_NOTICES = 0x90f9c8, OTHER_NOTICES = 0x90f9e8,
    CAR_DRIVER_KIND = 2, CAR_MOTION = 4, CAR_LOCAL_FLAG = 0x1a, CAR_ITEM = 0x20, CAR_ICON = 0x2c,
    CAR_SEAT = 0x32, CAR_XPOS = 0x6c, CAR_ZPOS = 0x70, CAR_LAP_TIME = 0x9a, CAR_BEST = 0x9c,
    CAR_LAP = 0xa2, CAR_RANK = 0xaa, CAR_NEXT_GATE = 0xae, CAR_REVERSE = 0xb0, CAR_FINISH = 0xb2,
    CAR_SOUND = 0xb4,
};

static uint8_t *span(const XtrRaceProgress *r, uint32_t at, uint32_t size)
{
    return xtr_ram_span(r->memory, at, size);
}

static uint8_t byte(const XtrRaceProgress *r, uint32_t at) { return *span(r, at, 1); }

static uint16_t read16(const XtrRaceProgress *r, uint32_t at)
{
    return xtr_read_be16(span(r, at, 2));
}

static uint32_t read32(const XtrRaceProgress *r, uint32_t at)
{
    return xtr_read_be32(span(r, at, 4));
}

static void put16(const XtrRaceProgress *r, uint32_t at, uint16_t v)
{
    xtr_write_be16(span(r, at, 2), v);
}

static void put32(const XtrRaceProgress *r, uint32_t at, uint32_t v)
{
    xtr_write_be32(span(r, at, 4), v);
}

static void notice(const XtrRaceProgress *r, uint32_t entry)
{
    r->notice_call(r->memory.context, entry);
}

static uint32_t extend(uint16_t n) { return n & 0x8000u ? 0xffff0000u | n : n; }

void xtr_race_progress_standings(const XtrRaceProgress *r, bool allow_solo_shortcut)
{
    if (r->trace) ++r->trace->standings;
    if (allow_solo_shortcut && read16(r, CAR_COUNT) == 1) {
        put16(r, 0x8e1784, 0);
        put16(r, 0x8e177c, 12);
    } else {
        xtr_assign_race_places(r->memory);
    }
}

static uint16_t notice_player(const XtrRaceProgress *r, uint32_t car)
{
    const uint16_t seat = read16(r, car + CAR_SEAT);
    return read16(r, 0x8e1416) ? (uint16_t)(seat - read16(r, 0x8e1418)) : seat;
}

static void cue_all_cars(const XtrRaceProgress *r, uint8_t cue)
{
    for (unsigned i = 0; i < 8; ++i) *span(r, CARS + i * CAR_STRIDE + CAR_SOUND, 1) = cue;
}

static void finish_notice(const XtrRaceProgress *r, uint32_t car)
{
    const XtrFinishCue cue = xtr_finish_cue(read16(r, car + CAR_RANK), read16(r, MODE) == 1);
    const uint16_t player = notice_player(r, car);
    XtrCallbackState *f = r->frame;
    const XtrCallbackState saved = *f;
    f->d[4] = cue.icon;
    f->d[5] = cue.text;
    f->d[6] = cue.style;
    f->d[7] = player;
    notice(r, 0x91cb38);
    *span(r, 0x91b722u + extend(player), 1) = 0x80;
    notice(r, 0x91ca64);
    notice(r, 0x91b634);
    *f = saved;
}

static void best_lap_notice(const XtrRaceProgress *r, uint32_t car)
{
    if (byte(r, SOUND_CUE) != 0x1c) {
        *span(r, SOUND_CUE, 1) = 0x13;
        cue_all_cars(r, 0x13);
    }
    XtrCallbackState *f = r->frame;
    const XtrCallbackState saved = *f;
    notice(r, 0x917fde);
    *f = saved;
    if (!read16(r, car + CAR_LOCAL_FLAG) || read16(r, car + CAR_FINISH)) return;
    const uint16_t player = notice_player(r, car);
    if (read16(r, NOTICE_TIME)) {
        f->d[7] = read16(r, NOTICE_PLAYER);
        notice(r, 0x91cad0);
    }
    put16(r, NOTICE_PLAYER, player);
    put16(r, NOTICE_TIME, 0x180);
    f->d[4] = 6;
    f->d[5] = 9;
    f->d[6] = 1;
    f->d[7] = player;
    notice(r, 0x91ca64);
    *f = saved;
}

static void complete_lap(const XtrRaceProgress *r, uint32_t car, bool alone, uint16_t timer)
{
    const uint16_t limit = read16(r, LAP_LIMIT);
    const bool human = read16(r, car + CAR_DRIVER_KIND) != 0;
    const XtrLapStep advance = xtr_advance_lap(read16(r, car + CAR_LAP), limit, alone, human);
    if (r->trace) ++r->trace->laps;
    if (advance.finish == XTR_OPPONENT_FINISH) {
        put16(r, car + CAR_FINISH, 1);
    } else if (advance.finish == XTR_HUMAN_FINISH) {
        if (r->trace) ++r->trace->human_finishes;
        put16(r, car + CAR_FINISH, 0xffff);
        const uint16_t finished = (uint16_t)(read16(r, FINISHERS) + 1u);
        put16(r, FINISHERS, finished);
        timer = (uint16_t)(read16(r, 0x8e1418) + read16(r, 0x8e141a));
        if (finished == timer) {
            put16(r, RESULT_DELAY, 200);
            put16(r, RESULT_STATE, 1);
        }
        if (read16(r, car + CAR_LOCAL_FLAG)) finish_notice(r, car);
    }
    if (read16(r, 0x90fb22) && human && !read16(r, car + CAR_ICON)) {
        put16(r, car + CAR_ITEM, 6);
        put16(r, car + CAR_ICON, 6);
    }
    if (advance.lap != 1) {
        if (advance.lap == limit && human && !(read16(r, LAST_LAP) & 0x8000u)) {
            put16(r, LAST_LAP, 0xffff);
            *span(r, SOUND_CUE, 1) = 0x1c;
            const XtrCallbackState saved = *r->frame;
            notice(r, 0x91fd88);
            *r->frame = saved;
            cue_all_cars(r, 0x1c);
        }
        const uint16_t elapsed = read16(r, car + CAR_LAP_TIME);
        const XtrLapRecord record = xtr_lap_record(elapsed, read16(r, car + CAR_BEST), read16(r, RACE_BEST), human);
        timer = record.recorded_ticks;
        if (record.decision == XTR_LAP_PERSONAL_BEST || record.decision == XTR_LAP_RACE_BEST)
            put16(r, car + CAR_BEST, timer);
        if (record.decision == XTR_LAP_RACE_BEST) {
            put16(r, RACE_BEST, timer);
            best_lap_notice(r, car);
        }
    }
    put16(r, car + CAR_LAP, advance.lap);
    put16(r, car + CAR_LAP_TIME, read16(r, car + CAR_FINISH) ? timer : 0);
}

static uint32_t gate_address(uint32_t gates, uint16_t index)
{
    return gates + 8u * extend((uint16_t)(index * 2u));
}

static XtrCheckpointGate gate(const XtrRaceProgress *r, uint32_t gates, uint16_t index)
{
    const uint8_t *p = span(r, gate_address(gates, index), 16);
    return (XtrCheckpointGate) {
        {xtr_read_be16(p), xtr_read_be16(p + 2)},
        {xtr_read_be16(p + 6), xtr_read_be16(p + 8)},
        {xtr_read_be16(p + 0xa), xtr_read_be16(p + 0xc)},
        xtr_read_be16(p + 0xe),
    };
}

static void update_car(const XtrRaceProgress *r, uint32_t car, uint16_t id, uint32_t gates, uint16_t count, bool alone)
{
    if (read16(r, car + CAR_MOTION) == 21 || (read16(r, car + CAR_FINISH) & 0x8000u)) return;
    const XtrCoursePoint place = {read16(r, car + CAR_XPOS) >> 1, read16(r, car + CAR_ZPOS) >> 1};
    uint16_t next = read16(r, car + CAR_NEXT_GATE);
    bool reversing = (read16(r, car + CAR_REVERSE) & 0x8000u) != 0;
    const XtrCheckpointGate current = gate(r, gates, next);
    if (xtr_passes_checkpoint(current, place, false)) {
        if (r->trace) ++r->trace->forward_gates;
        const XtrCheckpointStep step = xtr_next_checkpoint(next, count, reversing);
        if (step.clear_reverse) {
            put16(r, car + CAR_REVERSE, 0);
            reversing = false;
        } else if (step.lap) {
            const uint16_t untimed = !current.direction || (current.direction & 0x8000u) ?
                                     (uint16_t)(place.x - current.anchor.x) : place.x;
            complete_lap(r, car, alone, untimed);
        }
        next = step.checkpoint;
        put16(r, car + CAR_NEXT_GATE, next);
    }
    const uint16_t previous = xtr_previous_checkpoint(next, count);
    if (xtr_passes_checkpoint(gate(r, gates, previous), place, true)) {
        if (r->trace) ++r->trace->backward_gates;
        next = previous;
        put16(r, car + CAR_NEXT_GATE, next);
        if ((uint16_t)(next + 1u) == count) {
            put16(r, car + CAR_REVERSE, 0xffff);
            reversing = true;
        }
    }
    const uint32_t reference = read32(r, gate_address(gates, next));
    const XtrCoursePoint target = {(uint16_t)(reference >> 16), (uint16_t)reference};
    const uint16_t place_rank = read16(r, car + CAR_RANK);
    const XtrCarProgress progress = xtr_car_progress(target, place, next, count,
        read16(r, car + CAR_LAP), place_rank, read16(r, car + CAR_FINISH) != 0, reversing);
    put32(r, 0x8e1f1au + (uint32_t)id * 4u, progress.distance);
    const uint16_t rank = (uint16_t)(place_rank - 1u);
    put32(r, 0x8e1efau + 4u * extend(rank), (uint32_t)id << 16 | progress.word);
}

XtrRaceProgressResult xtr_race_progress_update(const XtrRaceProgress *r)
{
    if (read16(r, MODE) & 0x8000u) {
        switch (xtr_update_arena_progress(r->memory)) {
        case XTR_ARENA_PROGRESS_PUBLISH:
            xtr_race_progress_standings(r, false);
            return XTR_PROGRESS_PUBLISHED;
        case XTR_ARENA_PROGRESS_LOCKED:
        case XTR_ARENA_PROGRESS_WAIT: return XTR_PROGRESS_WAIT;
        case XTR_ARENA_PROGRESS_INVALID: return XTR_PROGRESS_BAD_ARENA;
        }
    }
    const uint16_t cars = read16(r, CAR_COUNT);
    const uint16_t interval = (uint16_t)(read16(r, INTERVAL) - 1u);
    put16(r, INTERVAL, interval);
    const uint16_t count = read16(r, GATE_COUNT);
    bool due = (interval & 0x8000u) != 0;
    if (!due) {
        const uint16_t final_gate = (uint16_t)(count - 1u);
        for (unsigned i = 0; i < cars; ++i)
            if (read16(r, CARS + i * CAR_STRIDE + CAR_NEXT_GATE) == final_gate) {
                due = true;
                break;
            }
    }
    if (!due) return XTR_PROGRESS_WAIT;
    put16(r, INTERVAL, 3);
    const uint32_t gates = read32(r, GATES);
    for (unsigned i = 0; i < cars; ++i) update_car(r, CARS + i * CAR_STRIDE, (uint16_t)(i + 1u), gates, count, cars == 1);
    xtr_race_progress_standings(r, true);
    return XTR_PROGRESS_PUBLISHED;
}

static void copy_notices(const XtrRaceProgress *r, uint32_t from, uint32_t to)
{
    for (unsigned i = 0; i < 32; i += 4) put32(r, to + i, read32(r, from + i));
}

static void show_notices(const XtrRaceProgress *r, uint32_t at, bool clear)
{
    XtrCallbackState *f = r->frame;
    const XtrCallbackState saved = *f;
    for (unsigned slot = 0; slot < 4; ++slot) {
        for (unsigned reg = 4; reg <= 7; ++reg, at += 2) f->d[reg] = extend(read16(r, at));
        notice(r, clear ? 0x91cad0 : 0x91ca64);
    }
    *f = saved;
}

void xtr_race_progress_results(const XtrRaceProgress *r)
{
    const uint32_t field = read32(r, FOREFRONT_FIELD);
    const XtrResultsStep step = xtr_results_tick(read16(r, RESULT_STATE), read16(r, RESULT_DELAY),
                                                field, read32(r, RESULT_START));
    switch (step.action) {
    case XTR_RESULTS_UNCHANGED:
        break;
    case XTR_RESULTS_WAIT:
        put16(r, RESULT_DELAY, step.countdown);
        break;
    case XTR_RESULTS_BEGIN:
        if (r->trace) ++r->trace->rollouts;
        put16(r, RESULT_DELAY, step.countdown);
        put16(r, RESULT_STATE, 0xffff);
        put32(r, 0x912ce4, 0x10101010);
        put32(r, 0x912cfc, 0x10101010);
        put32(r, RESULT_START, field);
        copy_notices(r, ACTIVE_NOTICES, FIRST_NOTICES);
        break;
    case XTR_RESULTS_PRIMARY:
        if (r->trace) ++r->trace->primary_results;
        show_notices(r, ACTIVE_NOTICES, true);
        copy_notices(r, FIRST_NOTICES, ACTIVE_NOTICES);
        show_notices(r, ACTIVE_NOTICES, false);
        break;
    case XTR_RESULTS_ALTERNATE:
        if (r->trace) ++r->trace->alternate_results;
        copy_notices(r, OTHER_NOTICES, ACTIVE_NOTICES);
        show_notices(r, ACTIVE_NOTICES, false);
        break;
    }
}
