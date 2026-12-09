#include "asset_arena.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "asset_arena.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)

enum { START = 0x1000, CELLS = 192, HEAD = START - 8, NO_INDEX = CELLS };
static bool busy[CELLS];
static uint32_t requests[CELLS];

static unsigned draw(uint32_t *seed, unsigned bound)
{
    *seed ^= *seed << 13;
    *seed ^= *seed >> 17;
    *seed ^= *seed << 5;
    return *seed % bound;
}

static uint32_t address(unsigned i) { return START + i * 8u; }
static unsigned cells(uint32_t bytes) { return (bytes + 7) / 8; }

static bool range_free(unsigned start, unsigned count)
{
    if (!count || count > CELLS - start) return false;
    for (unsigned i = start; i < start + count; ++i)
        if (busy[i]) return false;
    return true;
}

static unsigned find_space(unsigned count, bool reverse, uint32_t *previous)
{
    unsigned found = NO_INDEX;
    uint32_t last = HEAD;
    for (unsigned i = 0; i < CELLS;) {
        if (busy[i]) {
            ++i;
            continue;
        }
        const unsigned start = i++;
        while (i < CELLS && !busy[i]) ++i;
        if (i - start >= count) {
            found = reverse ? i - count : start;
            *previous = last;
            if (!reverse) break;
        }
        last = address(start);
    }
    return found;
}

static uint32_t largest(void)
{
    unsigned best = 0, run = 0;
    for (unsigned i = 0; i < CELLS; ++i) {
        run = busy[i] ? 0 : run + 1;
        if (run > best) best = run;
    }
    return best * 8u;
}

static void occupy(unsigned start, uint32_t bytes)
{
    CHECK(range_free(start, cells(bytes)));
    requests[start] = bytes;
    for (unsigned i = start; i < start + cells(bytes); ++i) busy[i] = true;
}

static void release(XtrAssetArena *arena, unsigned start)
{
    const unsigned span = cells(requests[start]);
    unsigned left = start, right = start + span;
    while (left && !busy[left - 1]) --left;
    while (right < CELLS && busy[right]) ++right;
    unsigned end = right;
    while (end < CELLS && !busy[end]) ++end;
    XtrArenaRelease r = {0};
    CHECK(span && xtr_asset_arena_release(arena, address(start), span * 8u + 8, &r) == XTR_ARENA_UNKNOWN);
    // Callers may free with any byte count that rounds to the same extent.
    CHECK(xtr_asset_arena_release(arena, address(start), span * 8u - 7u, &r) == XTR_ARENA_OK);
    CHECK(r.base == address(left) && r.size == span * 8u && r.left_size == (start - left) * 8u);
    CHECK(r.next_base == (right < CELLS ? address(right) : 0) && r.next_size == (end - right) * 8u);
    requests[start] = 0;
    for (unsigned i = start; i < start + span; ++i) busy[i] = false;
}

int main(void)
{
    XtrAssetArena arena;
    CHECK(xtr_asset_arena_init(&arena, START, address(CELLS)));
    CHECK(arena.head == HEAD && xtr_asset_arena_largest(&arena) == CELLS * 8u);
    XtrArenaAllocation allocation = {0};
    CHECK(xtr_asset_arena_allocate(&arena, 0, false, &allocation) == XTR_ARENA_NO_SPACE);
    CHECK(xtr_asset_arena_allocate(&arena, UINT32_MAX, false, &allocation) == XTR_ARENA_NO_SPACE);
    CHECK(xtr_asset_arena_claim(&arena, START + 1, 8) == XTR_ARENA_NO_SPACE);
    CHECK(xtr_asset_arena_claim(&arena, START - 8, 8) == XTR_ARENA_NO_SPACE);
    CHECK(xtr_asset_arena_claim(&arena, address(CELLS - 1), 16) == XTR_ARENA_NO_SPACE);
    uint32_t seed = 0x585452;
    for (unsigned i = 0; i < 35000; ++i) {
        const unsigned action = draw(&seed, 6), index = draw(&seed, CELLS);
        const uint32_t bytes = 1 + draw(&seed, 112);
        if (action < 2) {
            uint32_t previous = 0;
            const unsigned expected = find_space(cells(bytes), action == 1, &previous);
            const XtrArenaStatus rc = xtr_asset_arena_allocate(&arena, bytes, action == 1, &allocation);
            if (expected == NO_INDEX) CHECK(rc == XTR_ARENA_NO_SPACE);
            else {
                CHECK(rc == XTR_ARENA_OK && allocation.base == address(expected) && allocation.previous_free == previous);
                occupy(expected, bytes);
            }
        } else if (action == 2) {
            const uint32_t size = cells(bytes) * 8u;
            const bool fit = range_free(index, cells(size));
            CHECK(xtr_asset_arena_claim(&arena, address(index), size) == (fit ? XTR_ARENA_OK : XTR_ARENA_NO_SPACE));
            if (fit) occupy(index, size);
        } else {
            for (unsigned j = 0; j < CELLS; ++j) {
                const unsigned at = (index + j) % CELLS;
                if (requests[at]) {
                    release(&arena, at);
                    break;
                }
            }
        }
        CHECK(xtr_asset_arena_largest(&arena) == largest());
        for (unsigned j = 0; j < CELLS; ++j) {
            CHECK(xtr_asset_arena_contains(&arena, address(j), 1) == (requests[j] != 0));
            CHECK(!xtr_asset_arena_contains(&arena, address(j), requests[j] + 1));
        }
    }
    for (unsigned i = 0; i < CELLS; ++i)
        if (requests[i]) release(&arena, i);
    CHECK(xtr_asset_arena_largest(&arena) == CELLS * 8u);
    xtr_asset_arena_destroy(&arena);
    puts("35000 deterministic allocation operations agree with the occupancy model");
    return EXIT_SUCCESS;
}
