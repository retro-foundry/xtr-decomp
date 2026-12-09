#include "menu_race.h"
#include "menu_driver.h"

#include <string.h>

enum {
    MENU_LEAVE = 0x876a7a, MENU_STATE = 0x876894, INFINITE_KILLS = 0x7fff,
    KILL_LABEL = 0x8773aa, MENU_SEQUENCE = 0x878544, MENU_STEP = 0x878548,
    LEGS_LEFT = 0x87854a, COURSES_LEFT = 0x87854c, COURSE_LIST = 0x878552, COURSE = 0x878556,
    PICKER_REPEAT = 0x87856b, BROWSE_COURSE_LIST = 0x88096c,
    REPEAT_SINGLE = 0x87852a, REPEAT_ARENA = 0x878532,
};

static uint16_t read_word(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = m.span(m.context, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static void write_word(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = m.span(m.context, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void write_long(XtrMenuMemory m, uint32_t address, uint32_t value)
{
    write_word(m, address, (uint16_t)(value >> 16));
    write_word(m, address + 2, (uint16_t)value);
}

uint16_t xtr_limit_single_opponents(XtrMenuMemory m, uint16_t *capacity)
{
    const uint32_t count_address = 0x876a7c;
    const uint16_t slots = (uint16_t)(XTR_DRIVER_COUNT - read_word(m, XTR_DRIVER_SETTINGS + 0xa) -
                                     read_word(m, XTR_DRIVER_SETTINGS + 0xc));
    const uint16_t previous = read_word(m, count_address);
    const uint16_t count = (previous ^ 0x8000u) > (slots ^ 0x8000u) ? slots : previous;
    write_word(m, count_address, count);
    *capacity = slots;
    return count;
}

bool xtr_begin_arena_selection(XtrMenuMemory m)
{
    if (read_word(m, XTR_MENU_OPTION_STEP)) return false;
    write_word(m, XTR_DRIVER_SETTINGS + 0xe, 0);
    *m.span(m.context, MENU_LEAVE, 1) = 0xff;
    write_word(m, MENU_STATE, 3);
    return true;
}

XtrArenaLimitAdjustment xtr_adjust_arena_limit(XtrMenuMemory m)
{
    const uint16_t old = read_word(m, XTR_ARENA_LIMIT);
    const uint16_t step = read_word(m, XTR_MENU_OPTION_STEP);
    if (old == INFINITE_KILLS && (!step || step & 0x8000u))
        return (XtrArenaLimitAdjustment){old, step, old, false};
    uint16_t next = old == INFINITE_KILLS ? 5 : (uint16_t)(old + step);
    if (next & 0x8000u || next < 5) next = INFINITE_KILLS;
    else if (next > 50) next = 50;
    write_word(m, XTR_ARENA_LIMIT, next);
    return (XtrArenaLimitAdjustment){old, step, next, true};
}

uint32_t xtr_arena_limit_caption(XtrMenuMemory m)
{
    const uint16_t limit = read_word(m, XTR_ARENA_LIMIT);
    uint8_t *label = m.span(m.context, KILL_LABEL + 1, 8);
    if (limit == INFINITE_KILLS) memcpy(label, "INFINITE", 8);
    else {
        memset(label, ' ', 8);
        label[0] = (uint8_t)('0' + limit / 10);
        label[1] = (uint8_t)('0' + limit % 10);
    }
    return KILL_LABEL;
}

void xtr_seed_course_picker(XtrMenuMemory m)
{
    write_word(m, LEGS_LEFT, 0);
    write_word(m, COURSES_LEFT, 1);
    write_long(m, COURSE_LIST, BROWSE_COURSE_LIST);
    write_long(m, COURSE, BROWSE_COURSE_LIST);
}

uint32_t xtr_reopen_course_picker(XtrMenuMemory m, bool arena)
{
    const uint32_t sequence = arena ? REPEAT_ARENA : REPEAT_SINGLE;
    write_word(m, MENU_STEP, read_word(m, sequence));
    write_long(m, MENU_SEQUENCE, sequence + 2);
    *m.span(m.context, PICKER_REPEAT, 1) = 0xff;
    return sequence + 2;
}

bool xtr_menu_prepare_race(XtrMenuRaceService service, void *context)
{
    if (!service(context, XTR_MENU_REGISTER_COURSE))
        return false;
    service(context, XTR_MENU_LOAD_RACE_MODULE);
    service(context, XTR_MENU_RELEASE_DISPLAY);
    service(context, XTR_MENU_MARK_RACE_PENDING);
    return true;
}

XtrMenuRaceExit xtr_menu_restore_after_race(XtrMenuRaceService service, void *context)
{
    service(context, XTR_MENU_RESET_RACE_INPUT);
    service(context, XTR_MENU_RELEASE_COURSE);
    if (!service(context, XTR_MENU_ALLOCATE_DISPLAY))
        return XTR_MENU_RACE_NO_DISPLAY;
    service(context, XTR_MENU_RESTORE_DISPLAY);
    if (!service(context, XTR_MENU_RACE_REPORTED_ERROR))
        return XTR_MENU_RACE_RETURNED;
    service(context, XTR_MENU_NOTIFY_LINK_ERROR);
    return XTR_MENU_RACE_ERROR_NOTICE;
}
