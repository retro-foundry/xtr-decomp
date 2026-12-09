#include "race_arena.h"
#include "race_checkpoints.h"
#include "race_standings.h"

#include <string.h>

enum {
    DRIVER_BASE = 0x8e16da, DRIVER_STRIDE = 0xe2, DRIVER_COUNT = 0x8e1422, DRIVER_CAPACITY = 8,
    DRIVER_HUMAN = 2, DRIVER_ITEM = 0x2c, DRIVER_ID = 0x32, DRIVER_RANK = 0xaa, DRIVER_FINISHED = 0xb2,
    DRIVER_VICTIM_HITS = 0xd0, DRIVER_HITS = 0xe0,
    STANDINGS = 0x8e1efa, UPDATE_DELAY = 0x8e1536, RESULT_DELAY = 0x90fa0e, RESULT_STATE = 0x90fa10,
    DISTANCES = 0x8e1f1a, RANK_ADDRESSES = 0x917b24, POWER_FIRST = 0x8e1404, POWER_SECOND = 0x8e1406,
    POWER_SHIFT = 0x8e1408, RACE_MODE = 0x8e1540, TARGET_HITS = 0x90fa18,
    LOCAL_SPLIT = 0x8e1416, LOCAL_FIRST = 0x8e1418, LOCAL_VIEWS = 0x8e141c, EXTRA_VIEW = 0x8e1ecc,
    VIEW_ROWS = 0x8e142c, FIRST_STRIP = 0x8e1494, SECOND_STRIP = 0x8e1490,
    NOTICE_RECORDS = 0x90f9a8, EDGE_OFFSET = 0x91b720, EDGE_MARKERS = 0x91b722,
    EDGE_EXTRA = 0x91b726, STRIP_ROW_BYTES = 16,
};

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static uint16_t read_word(XtrEffectMemory memory, uint32_t address)
{
    const uint8_t *p = span(memory, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t read_long(XtrEffectMemory memory, uint32_t address)
{
    return (uint32_t)read_word(memory, address) << 16 | read_word(memory, address + 2);
}

static void write_word(XtrEffectMemory memory, uint32_t address, uint16_t value)
{
    uint8_t *p = span(memory, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static int32_t signed_word(uint16_t word)
{
    return word & 0x8000u ? (int32_t)word - 65536 : word;
}

void xtr_assign_race_places(XtrEffectMemory memory)
{
    XtrRacePlace order[DRIVER_CAPACITY];
    for (unsigned i = 0; i < DRIVER_CAPACITY; ++i) {
        const uint32_t row = STANDINGS + 4u * i;
        const uint16_t id = read_word(memory, row);
        order[i] = (XtrRacePlace){id, read_word(memory, row + 2),
                                 read_long(memory, DISTANCES + (uint32_t)(4 * signed_word(id)))};
    }
    xtr_sort_standings(order, DRIVER_CAPACITY);
    for (unsigned i = 0; i < DRIVER_CAPACITY; ++i) {
        const uint32_t row = STANDINGS + 4u * i;
        write_word(memory, row, order[i].car);
        write_word(memory, row + 2, order[i].progress);
        const uint32_t rank = read_long(memory, RANK_ADDRESSES + (uint32_t)(4 * signed_word(order[i].car)));
        write_word(memory, rank, (uint16_t)(i + 1u));
    }
    uint16_t positions[DRIVER_CAPACITY];
    unsigned humans = 0;
    for (unsigned i = 0; i < DRIVER_CAPACITY; ++i) {
        const uint32_t car = DRIVER_BASE + i * DRIVER_STRIDE;
        positions[i] = read_word(memory, car + DRIVER_RANK);
        if (read_word(memory, car + DRIVER_HUMAN)) humans |= 1u << i;
    }
    const uint16_t leader = xtr_leading_human(positions, DRIVER_CAPACITY, humans);
    write_word(memory, POWER_SHIFT,
               xtr_standings_power_shift(leader, read_word(memory, POWER_FIRST), read_word(memory, POWER_SECOND)));
}

XtrArenaProgress xtr_update_arena_progress(XtrEffectMemory memory)
{
    /* $917c0c: the scoreboard stops once a finish is posted. Absence
     * of a new publication does not mean the current order is empty. */
    if (read_word(memory, RESULT_STATE)) return XTR_ARENA_PROGRESS_LOCKED;
    const uint16_t next = (uint16_t)(read_word(memory, UPDATE_DELAY) - 1u);
    write_word(memory, UPDATE_DELAY, next);
    if (!(next & 0x8000u)) return XTR_ARENA_PROGRESS_WAIT;
    const unsigned count = read_word(memory, DRIVER_COUNT);
    if (!count || count > DRIVER_CAPACITY) return XTR_ARENA_PROGRESS_INVALID;

    write_word(memory, UPDATE_DELAY, 4);
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t car = DRIVER_BASE + i * DRIVER_STRIDE;
        const uint16_t place = (uint16_t)(read_word(memory, car + DRIVER_RANK) - 1u);
        const uint32_t row = STANDINGS + (uint32_t)(4 * signed_word(place));
        write_word(memory, row, (uint16_t)(i + 1u));
        write_word(memory, row + 2, xtr_arena_progress(read_word(memory, car + DRIVER_HITS)));
    }
    return XTR_ARENA_PROGRESS_PUBLISH;
}

bool xtr_clear_race_notice_strip(XtrEffectMemory memory, uint16_t player)
{
    /* $91cb38 blanks the two existing view strips but leaves the
     * last row, including the next view's boundary byte, alone. */
    const uint16_t rows = read_word(memory, VIEW_ROWS);
    if (rows < 2) return false;
    const uint16_t stride = (uint16_t)(rows * STRIP_ROW_BYTES);
    const uint32_t offset = (uint32_t)stride * player;
    const uint32_t bytes = (uint32_t)(rows - 1u) * STRIP_ROW_BYTES;
    const uint32_t first = read_long(memory, FIRST_STRIP) + offset;
    const uint32_t second = read_long(memory, SECOND_STRIP) + offset;
    memset(span(memory, first, bytes), 0, bytes);
    memset(span(memory, second, bytes), 0, bytes);
    return true;
}

bool xtr_update_race_edge_markers(XtrEffectMemory memory, uint16_t marker_word, XtrRaceEdges *edges)
{
    /* $91b634 publishes one boundary byte into both view banks.
     * The last extra view uses its own marker without advancing
     * the regular cursor, and $80 never receives the edge offset. */
    const uint16_t extra = read_word(memory, EXTRA_VIEW);
    const uint16_t count = (uint16_t)(read_word(memory, LOCAL_VIEWS) + extra);
    if (!count || count > DRIVER_CAPACITY) return false;
    *edges = (XtrRaceEdges){
        .first = read_long(memory, FIRST_STRIP) - STRIP_ROW_BYTES,
        .second = read_long(memory, SECOND_STRIP) - STRIP_ROW_BYTES,
        .marker_cursor = EDGE_MARKERS,
        .stride = (uint16_t)(read_word(memory, VIEW_ROWS) * STRIP_ROW_BYTES),
        .offset = read_word(memory, EDGE_OFFSET),
        .marker_word = marker_word,
    };
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t source = extra && i + 1u == count ? EDGE_EXTRA : edges->marker_cursor++;
        const uint8_t mark = *span(memory, source, 1);
        edges->marker_word = (uint16_t)((edges->marker_word & 0xff00u) | mark);
        if (mark != 0x80u) {
            const uint32_t adjusted = (uint32_t)edges->marker_word + edges->offset;
            edges->marker_word = (uint16_t)adjusted;
            edges->extend = adjusted > UINT16_MAX;
        }
        *span(memory, edges->first + 1, 1) = (uint8_t)edges->marker_word;
        *span(memory, edges->second + 1, 1) = (uint8_t)edges->marker_word;
        edges->first += edges->stride;
        edges->second += edges->stride;
    }
    return true;
}

bool xtr_finish_arena(XtrEffectMemory memory, XtrArenaFinish *finish)
{
    /* $9134a0 accepts the first finish, publishes the final ranks
     * before choosing the winner notice, then begins the result delay. */
    *finish = (XtrArenaFinish){.previous_state = read_word(memory, RESULT_STATE)};
    if (finish->previous_state) return true;
    const unsigned count = read_word(memory, DRIVER_COUNT);
    if (!count || count > DRIVER_CAPACITY) return false;
    write_word(memory, UPDATE_DELAY, 0);
    if (xtr_update_arena_progress(memory) != XTR_ARENA_PROGRESS_PUBLISH) return false;
    xtr_assign_race_places(memory);

    const bool split = read_word(memory, LOCAL_SPLIT) != 0;
    const uint16_t first = split ? read_word(memory, LOCAL_FIRST) : 0;
    uint16_t icon = 0;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t car = DRIVER_BASE + i * DRIVER_STRIDE;
        write_word(memory, car + DRIVER_FINISHED, UINT16_MAX);
        const bool winner = read_word(memory, car + DRIVER_RANK) == 1;
        const uint16_t player = (uint16_t)(read_word(memory, car + DRIVER_ID) - first);
        if (player >= DRIVER_CAPACITY || !xtr_clear_race_notice_strip(memory, player)) return false;
        *span(memory, EDGE_MARKERS + player, 1) = 0x80;
        const uint32_t notice = NOTICE_RECORDS + 8u * player;
        icon = winner ? 0 : 5;
        write_word(memory, notice, icon);
        write_word(memory, notice + 2, winner ? 9 : 4);
        write_word(memory, notice + 4, winner ? 2 : 1);
        write_word(memory, notice + 6, player);
    }
    XtrRaceEdges edges;
    if (!xtr_update_race_edge_markers(memory, icon, &edges)) return false;
    write_word(memory, RESULT_DELAY, 200);
    write_word(memory, RESULT_STATE, 1);
    finish->finished = true;
    finish->extend = edges.extend;
    return true;
}

XtrArenaAward xtr_award_arena_hit(XtrEffectMemory memory, uint32_t owner, uint32_t victim)
{
    /* Item hits and both airborne car contact orientations share
     * the protection, hit cap and match-point/finish rules. */
    XtrArenaAward award = {.owner = owner, .race_mode = read_word(memory, RACE_MODE)};
    if (!(award.race_mode & 0x8000u)) return award;
    if (read_word(memory, victim + DRIVER_ITEM) == 0xfffbu) {
        award.credit = XTR_CREDIT_PROTECTED;
        return award;
    }
    if (owner == victim) {
        award.credit = XTR_CREDIT_SELF;
        return award;
    }
    award.victim = read_word(memory, victim + DRIVER_ID);
    award.victim_counter = owner + DRIVER_VICTIM_HITS + (uint32_t)signed_word(award.victim);
    uint8_t *hits = span(memory, award.victim_counter, 1);
    if (*hits == 99) {
        award.credit = XTR_CREDIT_CAP;
        return award;
    }
    ++*hits;
    award.total = (uint16_t)(read_word(memory, owner + DRIVER_HITS) + 1u);
    write_word(memory, owner + DRIVER_HITS, award.total);
    award.target = read_word(memory, TARGET_HITS);
    award.credit = award.total == award.target ? XTR_CREDIT_WIN :
                    (uint16_t)(award.total + 1u) == award.target ? XTR_CREDIT_MATCH_POINT : XTR_CREDIT_AWARDED;
    return award;
}

void xtr_undo_arena_hit(XtrEffectMemory memory, const XtrArenaAward *award)
{
    --*span(memory, award->victim_counter, 1);
    write_word(memory, award->owner + DRIVER_HITS, (uint16_t)(award->total - 1u));
}
