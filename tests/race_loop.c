#include "native_storage.h"
#include "race_loop.h"
#include "race_dispatch.h"
#include "race_match_control.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "race_loop.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)
enum {
    EVENT_STAGE = 0x1000000, STACK = 0x40000, MENU_CONTINUATION = 0x86d926,
    READY = 0x8e14ae, ELAPSED = 0x8e14b0, BUSY = 0x8e14a6, FRAMES = 0x8e14aa,
    CLOCK_CAP = 0x8e14b4, QUEUED = 0x902340, DRAWING = 0x902342, PRESENTER = 0x8e1444,
    PAUSE = 0x8e151c, START = 0x90ecc4, NOTICE = 0x90fa0a, DEBOUNCE = 0x912c18,
    CONTROL_PERIOD = 0x8e153e, CONTROL_TIMER = 0x8e153c, DRIVER_INPUTS = 0x912c26,
    EFFECT_COUNT = 0x8e14c2, EFFECT_CLOCK = 0x8e14c6, DONE = 0x8e1506, SETTINGS = 0x8e1f60,
};

typedef struct {
    XtrNativeStorage data;
    XtrCallbackState frame;
    XtrRaceLoop loop;
    unsigned events, inputs, steps;
    uint32_t log[64];
    uint8_t controls;
    bool fire;
} Fixture;

static uint16_t read16(void *context, uint32_t at)
{
    return xtr_storage_peek16(&((Fixture *)context)->data, at);
}

static uint32_t read32(void *context, uint32_t at)
{
    return xtr_storage_peek32(&((Fixture *)context)->data, at);
}

static void write16(void *context, uint32_t at, uint16_t v)
{
    const uint8_t bytes[] = {(uint8_t)(v >> 8), (uint8_t)v};
    CHECK(xtr_storage_load(&((Fixture *)context)->data, at, bytes, sizeof(bytes)));
}

static void write32(void *context, uint32_t at, uint32_t v)
{
    write16(context, at, (uint16_t)(v >> 16));
    write16(context, at + 2, (uint16_t)v);
}

static void push(void *context, uint32_t v)
{
    Fixture *f = context;
    f->frame.a[7] -= 4;
    write32(f, f->frame.a[7], v);
}

static uint32_t pop(void *context, bool packed)
{
    Fixture *f = context;
    CHECK(packed || !(f->frame.a[7] & 1u));
    const uint32_t value = read32(f, f->frame.a[7]);
    f->frame.a[7] += 4;
    return value;
}

static void event(Fixture *f, uint32_t v)
{
    CHECK(f->events < sizeof(f->log) / sizeof(f->log[0]));
    f->log[f->events++] = v;
}

static void phase(void *context, uint32_t entry, uint32_t continuation)
{
    Fixture *f = context;
    event(f, entry);
    switch (entry) {
    case 0x91ca64:
        CHECK((uint16_t)f->frame.d[4] == 6 && (uint16_t)f->frame.d[5] == 9 &&
              (uint16_t)f->frame.d[6] == 1 && (uint16_t)f->frame.d[7] == 2);
        break;
    case 0x91cd50:
        CHECK((uint16_t)f->frame.d[0] == 3 && continuation == 0x91d1b8);
        f->frame.d[0] &= 0xffff0000u; /* One branch of the original range-limited random result. */
        break;
    case 0x913548:
        CHECK(f->frame.d[6] == read32(f, DRIVER_INPUTS));
        break;
    }
    f->frame.pc = continuation;
}

static void stage(void *context, XtrRaceFieldStage what) { event(context, EVENT_STAGE + (unsigned)what); }

static void input(void *context, uint8_t bits, bool fire)
{
    Fixture *f = context;
    ++f->inputs;
    f->controls = bits;
    f->fire = fire;
}

static bool returned(void *context) { return ((Fixture *)context)->frame.pc == MENU_CONTINUATION; }

static void step(void *context)
{
    Fixture *f = context;
    ++f->steps;
    switch (f->frame.pc) {
    case XTR_RACE_RENDER_WAIT: xtr_race_begin_render(&f->loop); break;
    case XTR_RACE_RENDER_RESUME: xtr_race_resume_render(&f->loop); break;
    default: CHECK(false);
    }
}

static void check_order(Fixture *f)
{
    static const uint32_t expected[] = {
        0x91c726, EVENT_STAGE + XTR_RACE_FIELD_PALETTE, 0x91ddf2, 0x91ca64, 0x91cd50,
        EVENT_STAGE + XTR_RACE_FIELD_EFFECT_SLOT, EVENT_STAGE + XTR_RACE_FIELD_COURSE_OBJECTS,
        EVENT_STAGE + XTR_RACE_FIELD_TRANSIENTS, 0x91841c, 0x911a8a, 0x913548, 0x91c926,
        EVENT_STAGE + XTR_RACE_FIELD_RESULTS, 0x91fdb6, 0x91ddb6,
    };
    write16(f, START, 3);
    write16(f, CLOCK_CAP, 1);
    write16(f, NOTICE, 9);
    write16(f, 0x90fa08, 2);
    write16(f, CONTROL_PERIOD, 3);
    write32(f, DRIVER_INPUTS, 0x81000004);
    f->frame.a[7] = STACK - 1; /* Packed old call frames may start on an odd byte. */
    f->frame.a[3] = 0x12345678;
    f->frame.d[6] = 0xaabbccdd;
    xtr_race_update_field(&f->loop);
    CHECK(f->events == sizeof(expected) / sizeof(expected[0]));
    CHECK(!memcmp(f->log, expected, sizeof(expected)));
    CHECK(read16(f, NOTICE) == 8 && read16(f, CONTROL_TIMER) == 3);
    CHECK(read16(f, FRAMES) == 1 && read16(f, READY) == 1 && read16(f, BUSY) == 1);
    CHECK(read32(f, EFFECT_COUNT) == 1 && read32(f, EFFECT_CLOCK) == 1);
    CHECK(f->frame.a[3] == 0x12345678 && f->frame.d[6] == 0xaabbccdd && f->frame.a[7] == STACK - 1);

    f->events = 0;
    write16(f, PAUSE, 1);
    write16(f, DEBOUNCE, 2);
    xtr_race_update_field(&f->loop);
    CHECK(f->events == 1 && f->log[0] == 0x91fdb6);
    CHECK(read16(f, DEBOUNCE) == 1 && read16(f, NOTICE) == 8 && read16(f, CONTROL_TIMER) == 3);
    CHECK(read16(f, FRAMES) == 1 && read16(f, ELAPSED) == 1 && read16(f, READY) == 2);
    CHECK(read32(f, EFFECT_COUNT) == 1 && read32(f, EFFECT_CLOCK) == 1);
}

static void check_publication(Fixture *f)
{
    f->events = f->steps = 0;
    f->frame.pc = XTR_RACE_RENDER_WAIT;
    f->frame.a[7] = STACK;
    push(f, MENU_CONTINUATION);
    write16(f, CLOCK_CAP, 2);
    write16(f, READY, 0);
    write16(f, BUSY, 0);
    write16(f, ELAPSED, 0);
    write16(f, QUEUED, 1);
    write16(f, DRAWING, 2);
    write32(f, 0x902234, 0x666666);
    write32(f, PRESENTER, XTR_RACE_FRAME_PUBLISHED);
    bool awaiting = true;
    CHECK(xtr_race_advance(&f->loop, 16, &awaiting) == XTR_RACE_LOOP_WAIT);
    CHECK(f->inputs == 1 && !f->fire && awaiting && !f->steps);
    CHECK(xtr_race_advance(&f->loop, 4, &awaiting) == XTR_RACE_LOOP_FRAME);
    CHECK(f->inputs == 2 && f->controls == 4 && !awaiting && f->steps == 1);
    CHECK(f->frame.pc == XTR_RACE_FRAME_PUBLISHED && read16(f, READY) == 0);
    CHECK(f->log[f->events - 3] == 0x911dcc && f->log[f->events - 2] == 0x91cfae &&
          f->log[f->events - 1] == 0x90fd08);
    CHECK(f->frame.a[7] == STACK - 8);

    write16(f, DONE, 1);
    write32(f, SETTINGS, 0x25000);
    write16(f, 0x25060, 2);
    f->frame.d[1] = 0x98765432;
    CHECK(xtr_race_advance(&f->loop, 16, &awaiting) == XTR_RACE_LOOP_MENU);
    CHECK(f->fire && f->frame.a[7] == STACK && f->frame.d[1] == 0x98760000 && f->frame.z);
    CHECK(!read16(f, 0x25060) && read16(f, QUEUED) == 0 && read16(f, DRAWING) == 1);
    CHECK(read16(f, 0x8e145c) == 1 && read32(f, 0x902344) == 0x666666);

    f->frame.pc = XTR_RACE_FRAME_PUBLISHED;
    write16(f, QUEUED, 3);
    CHECK(xtr_race_advance(&f->loop, 0, &awaiting) == XTR_RACE_LOOP_BROKEN_RING);
    CHECK(f->inputs == 3 && f->frame.a[7] == STACK);
}

static uint8_t *dispatch_span(void *context, uint32_t at, uint32_t size)
{
    uint8_t *span = xtr_storage_write_span(&((Fixture *)context)->data, at, size);
    CHECK(span);
    return span;
}

static XtrEffectMemory dispatch_memory(void *context)
{
    return (XtrEffectMemory){context, dispatch_span, 0x8e2d7c, 0, 0x8e38bc};
}

static void check_dispatch(Fixture *fixture)
{
    XtrCallbackState *f = &fixture->frame;
    const XtrRaceDispatch dispatch = {.context = fixture, .frame = f, .effects = dispatch_memory};
    *f = (XtrCallbackState){.a = {[7] = STACK - 1}, .pc = 0x91d42e};
    XtrRaceDispatchResult r = xtr_race_dispatch(&dispatch);
    CHECK(r.next == XTR_RACE_NOT_HANDLED && !r.fault.reason && f->pc == 0x91d42e);

    f->pc = XTR_MATCH_COUNTDOWN;
    f->d[0] = 6;
    r = xtr_race_dispatch(&dispatch);
    CHECK(r.fault.reason && r.fault.address == XTR_MATCH_COUNTDOWN && f->a[7] == STACK - 1);

    f->pc = 0x91dbf6;
    r = xtr_race_dispatch(&dispatch);
    CHECK(!r.fault.reason && r.next == XTR_RACE_POP_PACKED && f->a[7] == STACK - 1);

    f->pc = 0x91cd50;
    f->d[0] = 1;
    f->x = f->n = f->v = f->c = 1;
    write32(fixture, 0x91cd88, 0x01020304);
    r = xtr_race_dispatch(&dispatch);
    CHECK(!r.fault.reason && r.next == XTR_RACE_POP_ALIGNED && f->a[7] == STACK - 1);
    CHECK(f->d[0] == 0 && f->z && !f->x && !f->n && !f->v && !f->c);
    CHECK(read32(fixture, 0x91cd88) == 0x02040608);

    f->pc = XTR_MATCH_CLOCK;
    write32(fixture, STACK - 1, MENU_CONTINUATION);
    r = xtr_race_dispatch(&dispatch);
    CHECK(!r.fault.reason && r.next == XTR_RACE_CONTINUE);
    CHECK(f->pc == MENU_CONTINUATION && f->a[7] == STACK + 3);
}

int main(void)
{
    Fixture fixture = {0};
    CHECK(xtr_storage_create(&fixture.data));
    fixture.loop = (XtrRaceLoop){
        &fixture, &fixture.frame, read16, read32, write16, write32, push, pop, phase, stage, input, returned, step,
    };
    check_order(&fixture);
    check_publication(&fixture);
    check_dispatch(&fixture);
    xtr_storage_destroy(&fixture.data);
    puts("Race field ordering, dispatch continuations, paused audio, render wait and handoff passed");
    return EXIT_SUCCESS;
}
