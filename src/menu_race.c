#include "menu_race.h"
#include "menu_driver.h"

#include <string.h>

enum {
    MENU_LEAVE = 0x876a7a, MENU_STATE = 0x876894, MENU_CHANGE = 0x8768c7,
    MENU_DISPLAY = 0x876418, PREVIEW_DISPLAY = 0x87645a, MAIN_DISPLAY = 0xa918, INFINITE_KILLS = 0x7fff,
    KILL_LABEL = 0x8773aa, MENU_SEQUENCE = 0x878544, MENU_STEP = 0x878548,
    LEGS_LEFT = 0x87854a, COURSES_LEFT = 0x87854c, COURSE_LIST = 0x878552, COURSE = 0x878556,
    PICKER_REPEAT = 0x87856b, BROWSE_COURSE_LIST = 0x88096c,
    FINISHED = 0x878566, OPENED = 0x878568, RELEASE_OPEN = 0x878569, CANCELLED = XTR_DRIVER_LINK_FAILED,
    STEPS = 0x878500, SCRIPTS = 0x878510, INITIALIZERS = 0x87392a, RACE_MODES = 4,
    SEASON_OPTIONS = 0x876c7c, CUP_OPTIONS = 0x876ccc, ENGINES = 0x876d4c, SINGLE_OPPONENTS = 0x876a7c,
    REPEAT_SINGLE = 0x87852a, REPEAT_ARENA = 0x878532,
};

static uint8_t *byte(XtrMenuMemory m, uint32_t address)
{
    return m.span(m.context, address, 1);
}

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

static uint32_t read_long(XtrMenuMemory m, uint32_t address)
{
    return (uint32_t)read_word(m, address) << 16 | read_word(m, address + 2);
}

uint8_t xtr_competition_arm(XtrMenuMemory m)
{
    const uint8_t opened = *byte(m, OPENED);
    if (!opened) {
        *byte(m, OPENED) = 0xff;
        *byte(m, CANCELLED) = 0;
        write_word(m, MENU_STEP, 0);
    }
    return opened;
}

uint32_t xtr_competition_initializer(XtrMenuMemory m, uint16_t *mode)
{
    *mode = read_word(m, XTR_DRIVER_SETTINGS);
    return *mode >= 1 && *mode <= RACE_MODES ? read_long(m, INITIALIZERS + 4u * (*mode - 1)) : 0;
}

void xtr_competition_opened(XtrMenuMemory m)
{
    *byte(m, FINISHED) = 0;
    *byte(m, RELEASE_OPEN) = 0;
    write_long(m, MENU_DISPLAY, MAIN_DISPLAY);
}

void xtr_competition_close(XtrMenuMemory m, bool finish)
{
    if (finish) {
        *byte(m, FINISHED) = *byte(m, RELEASE_OPEN) = 0xff;
        write_word(m, MENU_STATE, 1);
    }
    if (*byte(m, RELEASE_OPEN))
        *byte(m, OPENED) = 0;
    write_long(m, MENU_DISPLAY, MAIN_DISPLAY);
    write_long(m, PREVIEW_DISPLAY, 0);
    *byte(m, MENU_CHANGE) = 0xff;
}

XtrCompetitionState xtr_competition_next_action(XtrMenuMemory m, bool returning_from_grid)
{
    if (returning_from_grid) {
        const uint8_t repeat = *byte(m, PICKER_REPEAT);
        if (!repeat) return (XtrCompetitionState){.action = XTR_COMPETITION_CANCEL};
    } else {
        *byte(m, PICKER_REPEAT) = 0;
        const uint8_t finished = *byte(m, FINISHED), cancelled = *byte(m, CANCELLED);
        if (finished) return (XtrCompetitionState){.action = XTR_COMPETITION_UNWIND};
        if (cancelled) return (XtrCompetitionState){.action = XTR_COMPETITION_CANCEL};
    }
    const uint16_t step = read_word(m, MENU_STEP);
    if (step & 0x8000)
        return (XtrCompetitionState){.action = XTR_COMPETITION_BUILD_GRID, .step = step};
    if (step >= RACE_MODES)
        return (XtrCompetitionState){.action = XTR_COMPETITION_INVALID_STEP, .step = step};
    return (XtrCompetitionState){.action = XTR_COMPETITION_RUN_STEP, .step = step,
                                 .callback = read_long(m, STEPS + 4u * step)};
}

uint32_t xtr_competition_advance(XtrMenuMemory m)
{
    const uint32_t cursor = read_long(m, MENU_SEQUENCE);
    write_word(m, MENU_STEP, read_word(m, cursor));
    write_long(m, MENU_SEQUENCE, cursor + 2);
    return cursor + 2;
}

uint32_t xtr_competition_begin_script(XtrMenuMemory m, uint16_t *mode)
{
    *mode = read_word(m, XTR_DRIVER_SETTINGS);
    if (*mode < 1 || *mode > RACE_MODES) return 0;
    write_long(m, MENU_SEQUENCE, read_long(m, SCRIPTS + 4u * (*mode - 1)));
    return xtr_competition_advance(m);
}

uint32_t xtr_competition_screen(XtrMenuMemory m, uint16_t screen)
{
    *byte(m, MENU_CHANGE) = 0xff;
    write_word(m, MENU_STATE, screen);
    write_long(m, MENU_DISPLAY, MAIN_DISPLAY);
    return xtr_competition_advance(m);
}

XtrCompetitionChoice xtr_choose_competition_option(XtrMenuMemory m, XtrCompetitionOption option)
{
    XtrCompetitionChoice out = {.adjustment = read_word(m, XTR_MENU_OPTION_STEP)};
    if (out.adjustment) return out;
    const uint32_t settings = XTR_DRIVER_SETTINGS;
    switch (option) {
    case XTR_PICK_SEASON:
        write_word(m, settings + 2, 1);
        write_word(m, settings + 0x62, read_word(m, SEASON_OPTIONS + 0x16));
        write_word(m, settings + 0xe, 7);
        break;
    case XTR_PICK_CUP:
        write_word(m, settings + 2, 0);
        write_word(m, settings + 0x64, read_word(m, CUP_OPTIONS + 0x16));
        write_word(m, settings + 0xe, 7);
        out.next_menu = ENGINES;
        return out;
    case XTR_PICK_THREE_WHEELER: case XTR_PICK_FUEL_INJECTION: case XTR_PICK_TURBO_NUTTER:
        write_word(m, settings + 2, (uint16_t)(option - XTR_PICK_THREE_WHEELER));
        break;
    case XTR_PICK_SINGLE_OPPONENTS:
        out.selected_opponents = read_word(m, SINGLE_OPPONENTS);
        write_word(m, settings + 0xe, out.selected_opponents);
        out.next_menu = ENGINES;
        return out;
    case XTR_PICK_BACK:
        out.next_menu = XTR_RACE_MODE_MENU;
        return out;
    }
    *byte(m, MENU_LEAVE) = 0xff;
    write_word(m, MENU_STATE, 3);
    return out;
}

XtrOpponentChoice xtr_adjust_single_opponents(XtrMenuMemory m)
{
    const uint16_t home_slots = (uint16_t)(XTR_DRIVER_COUNT - read_word(m, XTR_DRIVER_SETTINGS + 0xa));
    const uint16_t away = read_word(m, XTR_DRIVER_SETTINGS + 0xc);
    const uint16_t capacity = (uint16_t)(home_slots - away);
    uint16_t count = (uint16_t)(read_word(m, SINGLE_OPPONENTS) + read_word(m, XTR_MENU_OPTION_STEP));
    if ((count ^ 0x8000u) > (capacity ^ 0x8000u)) count = capacity;
    if (count & 0x8000u) count = 0;
    if (count > 7) count = 7;
    write_word(m, SINGLE_OPPONENTS, count);
    return (XtrOpponentChoice){.count = count, .capacity = capacity, .borrow = home_slots < away};
}

uint32_t xtr_competition_catalogue(XtrMenuMemory m, uint16_t mode)
{
    if (read_word(m, XTR_MENU_OPTION_STEP)) return 0;
    return mode == 1 ? CUP_OPTIONS : SEASON_OPTIONS;
}

void xtr_commit_competition_mode(XtrMenuMemory m, uint16_t mode)
{
    write_word(m, XTR_DRIVER_SETTINGS, mode);
}

uint32_t xtr_single_opponents_caption(XtrMenuMemory m, uint8_t *original_digit)
{
    const uint32_t label = 0x87736c;
    *original_digit = (uint8_t)read_word(m, SINGLE_OPPONENTS);
    *byte(m, label + 1) = (uint8_t)('0' + *original_digit);
    return label;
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
