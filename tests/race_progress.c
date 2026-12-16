#include "native_storage.h"
#include "race_progress.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "race_progress.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)
enum {
    CAR = 0x8e16da, STRIDE = 0xe2, COUNT = 0x8e1422, MODE = 0x8e1540, GATE_LIST = 0x310000,
    INTERVAL = 0x8e1536, RECORD = 0x8e1520, LIMIT = 0x8e1522, GLOBAL_CUE = 0x9202b0,
    FINISHERS = 0x90fa0c, DELAY = 0x90fa0e, RESULT = 0x90fa10, START = 0x90fa12,
    FIELD = 0x8e14b6, LIVE_NOTICES = 0x90f9a8, PRIMARY = 0x90f9c8, ALTERNATE = 0x90f9e8,
};

typedef struct {
    XtrNativeStorage storage;
    XtrCallbackState frame;
    XtrRaceProgressStats trace;
    XtrRaceProgress progress;
    unsigned calls;
    uint32_t notice[32], arg4[32], arg7[32];
} Fixture;

static uint8_t *span(void *context, uint32_t at, uint32_t bytes)
{
    Fixture *f = context;
    uint8_t *p = xtr_storage_write_span(&f->storage, at, bytes);
    CHECK(p);
    return p;
}

static void w16(Fixture *f, uint32_t at, uint16_t value)
{
    uint8_t *p = span(f, at, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void w32(Fixture *f, uint32_t at, uint32_t value)
{
    w16(f, at, (uint16_t)(value >> 16));
    w16(f, at + 2, (uint16_t)value);
}

static uint16_t r16(Fixture *f, uint32_t at) { return xtr_storage_peek16(&f->storage, at); }
static uint32_t r32(Fixture *f, uint32_t at) { return xtr_storage_peek32(&f->storage, at); }

static void call(void *context, uint32_t entry)
{
    Fixture *f = context;
    CHECK(f->calls < sizeof(f->notice) / sizeof(f->notice[0]));
    f->notice[f->calls] = entry;
    f->arg4[f->calls] = f->frame.d[4];
    f->arg7[f->calls++] = f->frame.d[7];
    f->frame.d[5] = 0xdeadbeef;
    f->frame.pc = entry;
}

static void line(Fixture *f, unsigned index, uint16_t across)
{
    const uint32_t at = GATE_LIST + 16 * index;
    w16(f, at, 50);
    w16(f, at + 2, across);
    w16(f, at + 6, 0);
    w16(f, at + 8, across);
    w16(f, at + 0xa, 100);
    w16(f, at + 0xc, across);
    w16(f, at + 0xe, 1);
}

static void test_laps(Fixture *f)
{
    w16(f, COUNT, 2);
    for (unsigned i = 0; i < 8; ++i) {
        w16(f, 0x8e1efau + i * 4, (uint16_t)(i + 1));
        w32(f, 0x917b24u + (i + 1) * 4, CAR + i * STRIDE + 0xaa);
    }
    w16(f, CAR + STRIDE + 4, 21); /* The second car is outside the gate update. */
    w16(f, MODE, 1);
    w16(f, LIMIT, 2);
    w16(f, 0x8e1f9e, 2);
    w32(f, 0x8e1fb6, GATE_LIST);
    line(f, 0, 150);
    line(f, 1, 100);
    w16(f, CAR + 0x6c, 100);
    w16(f, CAR + 0x70, 180);
    w16(f, CAR + 0xaa, 1);
    w16(f, CAR + 0xa2, 1);
    w16(f, INTERVAL, 2);
    CHECK(xtr_race_progress_update(&f->progress) == XTR_PROGRESS_WAIT);
    CHECK(r16(f, INTERVAL) == 1 && !f->trace.standings);

    w16(f, INTERVAL, 0);
    CHECK(xtr_race_progress_update(&f->progress) == XTR_PROGRESS_PUBLISHED);
    CHECK(r16(f, CAR + 0xae) == 1 && r16(f, CAR + 0xb0) == 0xffff && r16(f, CAR + 0xa2) == 1);
    CHECK(f->trace.backward_gates == 1 && !f->trace.laps);

    w16(f, CAR + 0x70, 220);
    CHECK(xtr_race_progress_update(&f->progress) == XTR_PROGRESS_PUBLISHED);
    CHECK(r16(f, CAR + 0xae) == 0 && !r16(f, CAR + 0xb0) && r16(f, CAR + 0xa2) == 1);
    CHECK(f->trace.forward_gates == 1 && !f->trace.laps);
    CHECK(r32(f, 0x8e1f1e) == 1600); /* Distance to the gate reference at (50, 150). */

    w16(f, CAR + 0xae, 1);
    w16(f, CAR + 2, 1);
    w16(f, CAR + 0x1a, 1);
    w16(f, CAR + 0x9a, 120);
    w16(f, CAR + 0x9c, 200);
    w16(f, RECORD, 200);
    w16(f, 0x90fb22, 1);
    f->frame.d[5] = 0x12345678;
    f->frame.pc = 0x91758a;
    CHECK(xtr_race_progress_update(&f->progress) == XTR_PROGRESS_PUBLISHED);
    CHECK(f->trace.laps == 1 && f->trace.forward_gates == 2);
    CHECK(r16(f, CAR + 0xa2) == 2 && r16(f, CAR + 0x9c) == 118 && r16(f, RECORD) == 118);
    CHECK(r16(f, CAR + 0x20) == 6 && r16(f, CAR + 0x2c) == 6);
    CHECK(!r16(f, CAR + 0x9a) && r16(f, 0x90fa0a) == 0x180);
    CHECK(*span(f, GLOBAL_CUE, 1) == 0x1c && *span(f, CAR + 7 * STRIDE + 0xb4, 1) == 0x1c);
    CHECK(f->calls == 3 && f->notice[0] == 0x91fd88 && f->notice[1] == 0x917fde && f->notice[2] == 0x91ca64);
    CHECK(f->frame.d[5] == 0x12345678 && f->frame.pc == 0x91758a);

    w16(f, 0x8e1418, 1);
    w16(f, CAR + 0xae, 1);
    w16(f, CAR + 0x9a, 150);
    CHECK(xtr_race_progress_update(&f->progress) == XTR_PROGRESS_PUBLISHED);
    CHECK(r16(f, CAR + 0xb2) == 0xffff && r16(f, CAR + 0xa2) == 3 && r16(f, CAR + 0x9a) == 150);
    CHECK(r16(f, FINISHERS) == 1 && r16(f, RESULT) == 1 && r16(f, DELAY) == 200);
    CHECK(f->trace.human_finishes == 1 && f->trace.laps == 2 && f->trace.standings == 4);
    CHECK(f->calls == 6 && f->notice[3] == 0x91cb38 && f->notice[4] == 0x91ca64 && f->notice[5] == 0x91b634);
    CHECK(*span(f, 0x91b722, 1) == 0x80 && f->frame.d[5] == 0x12345678);
}

static void test_results(Fixture *f)
{
    f->calls = 0;
    for (unsigned i = 0; i < 16; ++i) {
        w16(f, LIVE_NOTICES + i * 2, (uint16_t)(0x8000 + i));
        w16(f, ALTERNATE + i * 2, (uint16_t)(i + 8));
    }
    w16(f, DELAY, 1);
    w32(f, FIELD, 400);
    xtr_race_progress_results(&f->progress);
    CHECK(r16(f, DELAY) == 0 && !f->trace.rollouts && !f->calls);
    xtr_race_progress_results(&f->progress);
    CHECK(r16(f, DELAY) == 0xffff && r16(f, RESULT) == 0xffff && r32(f, START) == 400);
    CHECK(r32(f, 0x912ce4) == 0x10101010 && r32(f, 0x912cfc) == 0x10101010 && f->trace.rollouts == 1);
    CHECK(!memcmp(span(f, PRIMARY, 32), span(f, LIVE_NOTICES, 32), 32));
    xtr_race_progress_results(&f->progress);
    CHECK(f->calls == 8 && f->notice[0] == 0x91cad0 && f->notice[4] == 0x91ca64);
    CHECK(f->arg4[4] == 0xffff8000u && f->arg7[4] == 0xffff8003u && f->trace.primary_results == 1);
    w32(f, FIELD, 464);
    xtr_race_progress_results(&f->progress);
    CHECK(f->calls == 12 && f->notice[8] == 0x91ca64 && f->arg4[8] == 8 && f->trace.alternate_results == 1);
    CHECK(!memcmp(span(f, LIVE_NOTICES, 32), span(f, ALTERNATE, 32), 32));
    CHECK(f->frame.d[5] == 0x12345678 && f->frame.pc == 0x91758a);

    w16(f, MODE, 0x8000);
    CHECK(xtr_race_progress_update(&f->progress) == XTR_PROGRESS_WAIT); /* Arena finish locks standings. */
    CHECK(f->trace.standings == 4);
    w16(f, COUNT, 1);
    xtr_race_progress_standings(&f->progress, true);
    CHECK(r16(f, CAR + 0xa2) == 12 && !r16(f, CAR + 0xaa)); /* The original solo shortcut. */
}

int main(void)
{
    Fixture fixture = {0};
    CHECK(xtr_storage_create(&fixture.storage));
    fixture.progress = (XtrRaceProgress){{&fixture, span, 0, 0, 0, fixture.storage.race},
        &fixture.frame, call, &fixture.trace};
    test_laps(&fixture);
    test_results(&fixture);
    xtr_storage_destroy(&fixture.storage);
    puts("Forward and reverse lap gates, finish, record, and alternating results passed");
    return EXIT_SUCCESS;
}
