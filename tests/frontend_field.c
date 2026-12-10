#include "frontend_field.h"
#include "course_menu.h"
#include "frontend_startup.h"
#include "menu_flow.h"
#include "menu_ram.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "frontend_field.c:%d: %s\n", __LINE__, #expr); exit(1); } } while (0)

enum {
    BASE = 0x860000, TIMER = 0x8773ee, COOLDOWN = 0x878b30, MENU_INPUT = 0x878b32,
    PLAYER_INPUT = 0x878b36, SAMPLE_RACE_BOUNDARY = 0x8e0008
};

typedef struct {
    uint8_t bytes[0x30000];
    XtrCallbackState frame;
    XtrInputFrame latched;
    XtrControlEditor editor;
    bool wait_release, racing;
    unsigned steps, shutdowns, redraws, race_ticks;
    uint8_t race_controls;
    uint32_t step_end;
} Fixture;

static uint8_t *span(void *context, uint32_t address, uint32_t bytes)
{
    Fixture *f = context;
    CHECK(address >= BASE && (uint64_t)address - BASE + bytes <= sizeof f->bytes);
    return f->bytes + (address - BASE);
}

static void race(void *context, uint8_t controls)
{
    Fixture *f = context;
    ++f->race_ticks;
    f->race_controls = controls;
}

static void redraw(void *context)
{
    Fixture *f = context;
    ++f->redraws;
    f->frame.d[0] = 0;
    f->frame.pc = 0;
}

static void step(void *context)
{
    Fixture *f = context;
    ++f->steps;
    /* Use an intermediate callback unless the preceding step already set it. */
    f->frame.pc = f->frame.pc == 0x86c008 ? f->step_end : 0x86c008;
    if (f->frame.pc == SAMPLE_RACE_BOUNDARY) f->racing = true;
}

static void shutdown(void *context)
{
    ++((Fixture *)context)->shutdowns;
}

int main(void)
{
    static Fixture f;
    const XtrMenuMemory m = {&f, span};
    const XtrFrontendField field = {
        m, &f.frame, &f.latched, &f.editor, &f.wait_release, &f.racing,
        SAMPLE_RACE_BOUNDARY, race, redraw, step, shutdown, NULL
    };
    uint8_t *map = span(&f, XTR_BOOT_INPUT_MAP, XTR_CONTROL_SLOTS * XTR_CONTROL_BYTES);
    map[0] = XTR_CONTROL_KEYBOARD;
    map[XTR_CONTROL_BYTES] = 1; /* P2 owns slot 1. */
    const unsigned fire = 16;
    XtrInputFrame input = {.navigation = XTR_INPUT_HELP | XTR_INPUT_ESCAPE};
    input.port[1] = fire << 3; /* The fourth face button also confirms. */
    f.frame.pc = XTR_MENU_DISPATCH_ENTRY;
    f.step_end = XTR_COURSE_PREVIEW_WAIT;
    xtr_menu_write16(m, TIMER, 8);
    xtr_menu_write16(m, COOLDOWN, 7);
    xtr_menu_write16(m, XTR_DRIVER_SETTINGS + 0xa, 2);
    CHECK(xtr_frontend_tick(&field, &input, true));
    CHECK(f.steps == 2 && f.frame.pc == XTR_COURSE_PREVIEW_WAIT);
    CHECK(xtr_menu_read32(m, MENU_INPUT) == (1u << 10 | 1u << 5));
    CHECK(xtr_menu_read32(m, PLAYER_INPUT) == fire << 8);
    CHECK(xtr_menu_read16(m, TIMER) == 7 && xtr_menu_read16(m, COOLDOWN) == 6);
    CHECK(f.latched.port[1] == fire << 3); /* Binding still sees the physical button. */
    input.port[1] = fire;
    input.navigation = fire;

    /* A final keyboard bind repaints without advancing or changing its continuation. */
    f.frame.pc = XTR_MENU_DISPATCH_ENTRY;
    f.frame.d[0] = 1;
    f.editor = (XtrControlEditor){.action = 4, .binding = true, .armed = true};
    input.pressed_key = 0x20;
    CHECK(xtr_frontend_tick(&field, &input, false));
    CHECK(f.redraws == 1 && f.steps == 2);
    CHECK(f.frame.pc == XTR_MENU_DISPATCH_ENTRY && f.frame.d[0] == 1);
    CHECK(!f.editor.binding && f.wait_release && map[8] == 0x20);
    CHECK(xtr_menu_read16(m, COOLDOWN) == 5);

    xtr_menu_write16(m, XTR_DRIVER_SETTINGS + 0xa, 1);
    CHECK(xtr_frontend_tick(&field, &input, false));
    CHECK(xtr_menu_read32(m, MENU_INPUT) == 0 && xtr_menu_read32(m, PLAYER_INPUT) == fire << 8);
    input.navigation = XTR_INPUT_PAUSE;
    CHECK(xtr_frontend_tick(&field, &input, true) && !f.wait_release);
    CHECK(xtr_menu_read32(m, MENU_INPUT) == 1u << 10); /* Back/Select uses the same cancel action as Esc. */
    input.navigation = fire;
    f.step_end = SAMPLE_RACE_BOUNDARY;
    CHECK(xtr_frontend_tick(&field, &input, false));
    CHECK(xtr_menu_read32(m, MENU_INPUT) == fire && xtr_menu_read32(m, PLAYER_INPUT) == (fire | fire << 8));
    CHECK(f.racing && f.steps == 8);
    CHECK(!xtr_frontend_field_boundary(SAMPLE_RACE_BOUNDARY, false, SAMPLE_RACE_BOUNDARY));
    CHECK(xtr_frontend_field_boundary(SAMPLE_RACE_BOUNDARY, true, SAMPLE_RACE_BOUNDARY));

    input.navigation = fire | XTR_INPUT_HELP | XTR_INPUT_ESCAPE;
    CHECK(xtr_frontend_tick(&field, &input, true));
    CHECK(f.race_ticks == 1 && f.race_controls == (fire | XTR_INPUT_ESCAPE));
    CHECK(f.latched.pressed_key == input.pressed_key && f.steps == 8);
    CHECK(xtr_menu_read16(m, COOLDOWN) == 2);
    input.navigation = fire | XTR_INPUT_PAUSE;
    CHECK(xtr_frontend_tick(&field, &input, false));
    CHECK(f.race_ticks == 2 && f.race_controls == (fire | XTR_INPUT_ESCAPE));

    f.racing = false;
    f.step_end = XTR_FRONTEND_SHUTDOWN;
    CHECK(xtr_frontend_tick(&field, &input, false));
    CHECK(f.shutdowns == 1 && f.steps == 10);
    input.pressed_key = 0;
    CHECK(xtr_frontend_tick(&field, &input, false));
    CHECK(f.shutdowns == 1 && f.steps == 10 && f.latched.pressed_key == 0x20);
    return 0;
}
