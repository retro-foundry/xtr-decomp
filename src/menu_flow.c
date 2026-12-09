#include "menu_flow.h"
#include "menu_callback.h"

/* $86d926: finish one callback and at most one menu initializer
 * before yielding. Either can own the continuation across SDL fields. */
void xtr_dispatch_menu(XtrCallbackState *f, XtrMenuMemory m)
{
    if (f->pc == XTR_MENU_DISPATCH_ENTRY) {
        const uint32_t callback = xtr_menu_callback(m);
        f->d[0] = callback;
        xtr_callback_test(f, 32, callback);
        if (callback) {
            f->a[0] = callback;
            xtr_menu_call_then(f, m, callback, XTR_MENU_AFTER_CALLBACK);
            return;
        }
        f->pc = XTR_MENU_AFTER_CALLBACK;
    }
    if (f->pc == XTR_MENU_AFTER_CALLBACK) {
        const XtrMenuTransition change = xtr_menu_transition(m);
        xtr_callback_test(f, 8, change.requested);
        if (change.requested) {
            xtr_callback_word(&f->d[0], change.state);
            xtr_callback_test(f, 16, change.state);
            if (change.state) {
                xtr_callback_word(&f->d[0], (uint16_t)xtr_callback_sum(f, 16, change.state, 1, true));
                xtr_callback_test(f, 32, change.callback);
                f->a[0] = change.initializer;
                xtr_menu_call_then(f, m, change.initializer, XTR_MENU_FINISH_PASS);
                return;
            }
        }
    }
    const uint8_t stop = xtr_menu_exit_requested(m);
    xtr_callback_test(f, 8, stop);
    f->pc = stop ? xtr_menu_pop(f, m) : XTR_MENU_DISPATCH_ENTRY;
}

XtrMenuInput xtr_menu_input_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    const XtrMenuPoll poll = xtr_poll_menu(m);
    if (poll.cooldown) {
        xtr_callback_test(f, 16, poll.cooldown);
    } else {
        f->d[0] = poll.controls;
        xtr_callback_test(f, 32, poll.controls);
        if (poll.action == XTR_MENU_FIRE || (poll.action == XTR_MENU_IDLE && (poll.controls & 16u)))
            xtr_callback_test(f, 8, poll.held);
        else f->z = poll.action == XTR_MENU_IDLE;
    }
    return poll.action;
}

void xtr_menu_fire_frame(XtrCallbackState *f, XtrMenuMemory m, XtrMenuFireContext context)
{
    const XtrMenuFirePoll poll = xtr_poll_menu_fire(m, context);
    if (poll.cooldown) {
        xtr_callback_test(f, 16, poll.cooldown);
    } else {
        f->d[0] = poll.controls;
        xtr_callback_test(f, 32, poll.controls);
        if (poll.checked_latch) xtr_callback_test(f, 8, poll.held);
        else f->z = 1;
    }
}

bool xtr_menu_cursor_frame(XtrCallbackState *f, XtrMenuMemory m, bool open, bool down)
{
    XtrMenuCursor cursor;
    if (!(open ? xtr_open_menu(m, f->a[0], &cursor) : xtr_move_menu_cursor(m, down, &cursor))) return false;
    f->a[0] = cursor.menu;
    f->a[1] = cursor.item;
    xtr_callback_word(&f->d[0], cursor.selected);
    if (down) xtr_callback_word(&f->d[1], cursor.last);
    if (cursor.changed_extend) f->x = cursor.extend;
    xtr_callback_test(f, 16, open ? 2 : cursor.selected);
    return true;
}

XtrPlayerCountAction xtr_player_count_frame(XtrCallbackState *f, XtrMenuMemory m, uint16_t count)
{
    const XtrPlayerCountAction action = xtr_select_player_count(m, count);
    if (action == XTR_PLAYERS_IGNORE_ADJUSTMENT) {
        xtr_callback_compare(f, 16, xtr_menu_read16(m, XTR_MENU_OPTION_STEP), 0);
        return action;
    }
    f->d[0] = count;
    f->a[0] = action == XTR_PLAYERS_OPEN_MODES ? XTR_RACE_MODE_MENU : XTR_DRIVER_SETTINGS;
    if (!xtr_menu_read8(m, XTR_DRIVER_LINK)) xtr_callback_test(f, 8, 0);
    else if (action == XTR_PLAYERS_WAIT_FOR_HOST) xtr_callback_test(f, 16, 3);
    else xtr_callback_compare(f, 8, xtr_menu_read8(m, XTR_DRIVER_LINK_ROLE), 1);
    return action;
}

/* $8738b8: bind the authored driver slots to the selected mode. */
bool xtr_start_driver_grid(XtrCallbackState *f, XtrMenuMemory m)
{
    XtrStartingGrid grid;
    if (!xtr_seed_starting_grid(m, &grid)) return false;
    const uint16_t humans = (uint16_t)(grid.local + grid.linked);
    f->d[0] = xtr_callback_sum(f, 16, grid.mode, 1, true);
    /* The old append pass leaves the last slot offset if seat seven
     * is linked, otherwise it leaves the linked type tag. */
    f->d[1] = grid.linked && humans == XTR_DRIVER_COUNT ? 2 * (XTR_DRIVER_COUNT - 1) : 2;
    xtr_callback_word(&f->d[2], grid.opponents);
    xtr_callback_word(&f->d[3], grid.requested_opponents ? humans : grid.mode);
    xtr_callback_word(&f->d[4], grid.requested_opponents ? (uint16_t)(XTR_DRIVER_COUNT - humans) : grid.engine_class);
    f->d[5] = (f->d[5] & 0xffffff00u) | grid.engine_override;
    f->a[0] = XTR_DRIVER_SETTINGS;
    f->a[1] = grid.begin_mode;
    xtr_menu_call_then(f, m, grid.begin_mode, XTR_DRIVER_START_GRID_RETURN);
    return true;
}

void xtr_finish_computer_driver_list(XtrCallbackState *f, uint32_t end)
{
    f->a[0] = end;
    f->a[1] = XTR_DRIVER_TAKEN + XTR_DRIVER_COUNT;
    xtr_callback_word(&f->d[0], 0xffff);
    f->d[1] = xtr_callback_sum(f, 32, 7, 1, false);
}

bool xtr_driver_input_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    XtrDriverPoll poll;
    if (!xtr_poll_drivers(m, &poll)) return false;
    xtr_callback_test(f, 16, poll.cooldown);
    if (poll.cooldown) return true;
    f->d[6] = poll.controls;
    xtr_callback_word(&f->d[7], poll.count);
    f->a[4] = XTR_DRIVER_CONFIRMED;
    f->a[5] = XTR_DRIVER_SELECTED;
    /* Preserve the fields read by the remaining callers. SDL does not
     * dereference the original display aliases. */
    for (unsigned i = 0; i < (poll.count ? poll.count : 1u); ++i) {
        const XtrDriverChoice *pick = &poll.choices[i];
        f->d[0] = xtr_callback_sum(f, 16, poll.first, i, false);
        xtr_callback_test(f, 8, pick->was_confirmed);
        switch (pick->action) {
        case XTR_DRIVER_IDLE: f->z = 1; break;
        case XTR_DRIVER_LOCKED: break;
        case XTR_DRIVER_LEFT: case XTR_DRIVER_RIGHT:
            f->a[0] = xtr_menu_read32(m, 0x8766ca) + 0x1c0u * i;
            f->a[1] = f->a[0] + 0xe0;
            f->a[2] = 0x877b54;
            f->d[0] = 0x1a;
            xtr_callback_word(&f->d[1], 4);
            f->d[2] = xtr_menu_read32(m, f->a[2] + 4u * pick->driver);
            xtr_callback_test(f, 16, 10);
            break;
        case XTR_DRIVER_TAKEN_BY_ANOTHER: case XTR_DRIVER_ACCEPT:
            f->a[0] = 0x877b44 + 4 * i;
            f->a[1] = XTR_DRIVER_CONFIRMED;
            f->a[2] = XTR_DRIVER_SELECTED;
            f->a[3] = XTR_DRIVER_TAKEN;
            xtr_callback_word(&f->d[1], pick->driver);
            if (pick->action == XTR_DRIVER_ACCEPT) {
                xtr_callback_sum(f, 16, (uint16_t)(pick->accepted_total - 1), 1, false);
                f->d[0] = poll.count;
                if (pick->done) f->a[0] = XTR_DRIVER_SETTINGS;
                if (pick->filled_computer_slots) xtr_finish_computer_driver_list(f, pick->computer_end);
            }
            xtr_callback_test(f, 16, 10);
            break;
        }
        if (i + 1u < XTR_DRIVER_PADS) xtr_callback_compare(f, 16, poll.count, i + 2u);
    }
    return true;
}

bool xtr_driver_menu_yield(uint32_t pc)
{
    return pc == 0x8701de || pc == 0x870218 || pc == 0x870232;
}

static bool driver_done(XtrCallbackState *f, XtrMenuMemory m)
{
    const uint8_t flag = xtr_menu_read8(m, XTR_DRIVER_DONE);
    xtr_callback_test(f, 8, flag);
    return flag != 0;
}

static bool driver_link_failed(XtrCallbackState *f, XtrMenuMemory m)
{
    xtr_callback_test(f, 16, f->d[0]);
    if (f->z) return false;
    xtr_menu_write8(m, XTR_DRIVER_LINK_FAILED, 0xff);
    return true;
}

bool xtr_driver_menu_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    switch (f->pc) {
    case XTR_DRIVER_MODAL_ENTRY:
        if (driver_done(f, m)) {
            f->pc = XTR_DRIVER_LEAVE_ENTRY;
        } else {
            f->a[0] = XTR_DRIVER_SETTINGS;
            xtr_callback_test(f, 8, xtr_menu_read8(m, XTR_DRIVER_LINK));
            if (f->z) f->pc = 0x8701de;
            else {
                xtr_callback_compare(f, 8, xtr_menu_read8(m, XTR_DRIVER_LINK_ROLE), 1);
                if (f->z) xtr_menu_call_then(f, m, 0x86e0aa, 0x870202);
                else f->pc = 0x870232;
            }
        }
        break;
    case 0x8701de:
        if (!xtr_driver_input_frame(f, m)) return false;
        if (driver_done(f, m)) xtr_menu_call_then(f, m, XTR_DRIVER_LEAVE_ENTRY, 0x8701f0);
        break;
    case 0x870202:
        if (driver_link_failed(f, m)) xtr_menu_call_then(f, m, XTR_DRIVER_LEAVE_ENTRY, 0x870212);
        else f->pc = 0x870218;
        break;
    case 0x870218: case 0x870232: {
        const uint32_t resume = f->pc == 0x870218 ? 0x87022a : 0x870244;
        if (!xtr_driver_input_frame(f, m)) return false;
        if (driver_done(f, m)) xtr_menu_call_then(f, m, 0x86e082, resume);
        break;
    }
    case 0x87022a: xtr_menu_call_then(f, m, XTR_DRIVER_LEAVE_ENTRY, 0x870230); break;
    case 0x870244: xtr_menu_call_then(f, m, 0x86e0aa, 0x87024a); break;
    case 0x87024a:
        driver_link_failed(f, m);
        xtr_finish_computer_driver_list(f, xtr_fill_computer_drivers(m));
        xtr_menu_call_then(f, m, XTR_DRIVER_LEAVE_ENTRY, 0x87025e);
        break;
    case 0x8701f0: case 0x870212: case 0x870230: case 0x87025e: xtr_menu_return(f, m); break;
    default: return false;
    }
    return true;
}

static void competition_opened(XtrCallbackState *f, XtrMenuMemory m)
{
    xtr_competition_opened(m);
    xtr_callback_test(f, 32, 0xa918);
    xtr_menu_return(f, m);
}

/* $8737c2 and $873fb8: choose and resume the authored menu script.
 * Serial-specific continuations remain outside the hosted routes. */
bool xtr_menu_competition_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    switch (f->pc) {
    case XTR_COMPETITION_OPEN: {
        const uint8_t seen = xtr_competition_arm(m);
        xtr_callback_test(f, 8, seen);
        if (seen) competition_opened(f, m);
        else xtr_menu_call_then(f, m, 0x86d266, XTR_COMPETITION_AFTER_MUSIC);
        break;
    }
    case XTR_COMPETITION_AFTER_MUSIC: {
        uint16_t mode;
        const uint32_t initializer = xtr_competition_initializer(m, &mode);
        if (!initializer) return false;
        f->a[0] = XTR_DRIVER_SETTINGS;
        xtr_callback_word(&f->d[0], (uint16_t)xtr_callback_sum(f, 16, mode, 1, true));
        f->a[1] = initializer;
        xtr_menu_call_then(f, m, initializer, XTR_COMPETITION_OPENED);
        break;
    }
    case XTR_COMPETITION_OPENED: competition_opened(f, m); break;
    case XTR_COMPETITION_CLOSE:
        xtr_competition_close(m, false);
        xtr_callback_test(f, 32, 0);
        xtr_menu_return(f, m);
        break;
    case XTR_COMPETITION_STEP: case XTR_COMPETITION_GRID_RETURN: {
        const XtrCompetitionState step = xtr_competition_next_action(m, f->pc == XTR_COMPETITION_GRID_RETURN);
        switch (step.action) {
        case XTR_COMPETITION_UNWIND: case XTR_COMPETITION_CANCEL:
            xtr_competition_close(m, step.action == XTR_COMPETITION_CANCEL);
            xtr_callback_test(f, 32, 0);
            xtr_menu_return(f, m);
            break;
        case XTR_COMPETITION_BUILD_GRID: case XTR_COMPETITION_RUN_STEP:
            xtr_callback_word(&f->d[0], step.step);
            xtr_callback_test(f, 16, step.step);
            if (step.action == XTR_COMPETITION_BUILD_GRID) {
                xtr_menu_call_then(f, m, XTR_DRIVER_START_GRID_ENTRY, XTR_COMPETITION_GRID_RETURN);
            } else {
                f->a[0] = step.callback ? step.callback : 0x878500;
                f->d[0] = step.callback;
                xtr_callback_test(f, 32, step.callback);
                if (step.callback) xtr_menu_call_then(f, m, step.callback, XTR_COMPETITION_STEP_RETURN);
                else xtr_menu_return(f, m);
            }
            break;
        case XTR_COMPETITION_INVALID_STEP: return false;
        }
        break;
    }
    case XTR_COMPETITION_STEP_RETURN: xtr_menu_return(f, m); break;
    case XTR_COMPETITION_OPEN_SCRIPT: case XTR_COMPETITION_SELECT_COURSE: {
        const bool course = f->pc == XTR_COMPETITION_SELECT_COURSE;
        if (course) xtr_menu_push(f, m, f->a[0]);
        f->a[0] = XTR_DRIVER_SETTINGS;
        xtr_callback_test(f, 8, xtr_menu_read8(m, XTR_DRIVER_LINK));
        if (course) f->pc = f->z ? XTR_COMPETITION_COURSE_PICKER : 0x87403e;
        else f->pc = f->z ? XTR_COMPETITION_BEGIN_SCRIPT : 0x873fc6;
        break;
    }
    case XTR_COMPETITION_BEGIN_SCRIPT: {
        uint16_t mode;
        f->a[1] = xtr_competition_begin_script(m, &mode);
        if (!f->a[1]) return false;
        xtr_callback_word(&f->d[0], (uint16_t)xtr_callback_sum(f, 16, mode, 1, true));
        xtr_callback_test(f, 32, f->a[1]);
        xtr_menu_return(f, m);
        break;
    }
    case XTR_COMPETITION_DRIVERS: case XTR_COMPETITION_COURSE_PICKER: case XTR_COMPETITION_PREVIEW: {
        const bool restore_saved_a0 = f->pc == XTR_COMPETITION_COURSE_PICKER;
        const uint16_t screen = f->pc == XTR_COMPETITION_DRIVERS ? 4 : restore_saved_a0 ? 5 : 6;
        f->a[1] = xtr_competition_screen(m, screen);
        xtr_callback_test(f, 32, f->a[1]);
        if (restore_saved_a0) f->a[0] = xtr_menu_pop(f, m);
        xtr_menu_return(f, m);
        break;
    }
    case XTR_COMPETITION_ADVANCE:
        f->a[1] = xtr_competition_advance(m);
        xtr_callback_test(f, 32, f->a[1]);
        xtr_menu_return(f, m);
        break;
    default: return false;
    }
    return true;
}

uint32_t xtr_competition_choice_frame(XtrCallbackState *f, XtrMenuMemory m, XtrCompetitionOption option)
{
    const XtrCompetitionChoice choice = xtr_choose_competition_option(m, option);
    xtr_callback_compare(f, 16, choice.adjustment, 0);
    if (choice.adjustment) return 0;
    if (option == XTR_PICK_SEASON) f->a[1] = 0x876c7c;
    if (option == XTR_PICK_CUP) f->a[1] = 0x876ccc;
    if (option == XTR_PICK_SINGLE_OPPONENTS) xtr_callback_word(&f->d[0], choice.selected_opponents);
    f->a[0] = choice.next_menu ? choice.next_menu : XTR_DRIVER_SETTINGS;
    if (option != XTR_PICK_BACK)
        xtr_callback_test(f, 16, option == XTR_PICK_CUP ? 7 : option == XTR_PICK_SINGLE_OPPONENTS
                          ? choice.selected_opponents : 3);
    return choice.next_menu;
}

void xtr_single_opponents_frame(XtrCallbackState *f, XtrMenuMemory m)
{
    const XtrOpponentChoice choice = xtr_adjust_single_opponents(m);
    f->a[0] = XTR_DRIVER_SETTINGS;
    xtr_callback_word(&f->d[0], choice.count);
    xtr_callback_word(&f->d[1], choice.capacity);
    f->x = choice.borrow;
    xtr_callback_test(f, 16, choice.count);
}
