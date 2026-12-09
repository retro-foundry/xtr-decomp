#include "menu_panels.h"
#include "finish_screen.h"
#include "menu_ram.h"
#include "season_flow.h"

enum {
    DISPLAY = 0x876418, MENU_DISPLAY = 0xa918, DETAIL_DISPLAY = 0xdf60,
    RESULTS = 0x8729b2, RESULTS_WAIT = 0x8730ea, INITIALS_WAIT = 0x873284,
    AWARD = 0x8734e0, AWARD_WAIT = 0x8736e2, GAME_OVER = 0x873b4c, GAME_OVER_WAIT = 0x873c08,
    BONUS = 0x873c68, BONUS_WAIT = 0x873ce0, GARAGE = 0x87156a, GARAGE_WAIT = 0x87156e,
    RESET_DISPLAY = 0x86c65a, RESET_INPUT = 0x86c674, SCORE_RESULTS = 0x873042, SORT_POINTS = 0x87309a,
    OPEN_MENU = 0x86e486, MENU_UP = 0x86e4da, MENU_DOWN = 0x86e52a, MENU_FIRE = 0x86e590,
};

static void resume_menu(XtrCallbackState *f, XtrMenuMemory m)
{
    f->pc = xtr_menu_read32(m, f->a[7]);
    f->a[7] += 4;
}

bool xtr_menu_panel_waiting(uint32_t entry)
{
    return entry == RESULTS_WAIT || entry == INITIALS_WAIT || entry == AWARD_WAIT ||
           entry == GAME_OVER_WAIT || entry == BONUS_WAIT || entry == GARAGE_WAIT;
}

static XtrMenuPanelFault show_results(XtrMenuPanels *state, XtrCallbackState *f,
                                     const XtrMenuPanelHost *h, XtrPostRacePage page)
{
    xtr_menu_write32(h->memory, DISPLAY, DETAIL_DISPLAY);
    h->art(h->context, XTR_PANEL_CLEAR_TEXT, 0);
    state->result_page = page;
    if (page == XTR_POST_STANDINGS) {
        h->call(h->context, SORT_POINTS);
        if (!xtr_draw_season_standings(h->memory, h->text, h->context))
            return (XtrMenuPanelFault){"invalid XTR standings roster", XTR_SEASON_ROSTER};
    } else if (!xtr_draw_post_race(h->memory, page, h->text, h->context)) {
        return (XtrMenuPanelFault){"invalid XTR results roster or race mode", XTR_SEASON_SETTINGS};
    }
    xtr_begin_results_confirm(h->memory);
    f->pc = RESULTS_WAIT;
    return (XtrMenuPanelFault){0};
}

static bool record_letter(const XtrMenuPanelHost *h, unsigned col, uint8_t letter)
{
    return h->glyph(h->context, letter == '[' ? '<' : letter, col, 16, 4);
}

static void prepare_results_background(const XtrMenuPanelHost *h)
{
    h->call(h->context, RESET_DISPLAY);
    h->art(h->context, XTR_PANEL_MENU_BACKGROUND, 0);
    h->call(h->context, RESET_INPUT);
    h->art(h->context, XTR_PANEL_SPONSOR, 0);
}

static XtrMenuPanelFault open_results(XtrMenuPanels *state, XtrCallbackState *f, const XtrMenuPanelHost *h)
{
    prepare_results_background(h);
    h->call(h->context, SCORE_RESULTS);
    const XtrPostRacePage page = xtr_post_race_page(h->memory);
    if (!xtr_post_race_may_set_record(h->memory) || !xtr_begin_initials(h->memory, &state->initials))
        return show_results(state, f, h, page);
    h->call(h->context, RESET_INPUT);
    h->art(h->context, XTR_PANEL_LAP_RECORD, 0);
    h->art(h->context, XTR_PANEL_CLEAR_TEXT, 0);
    xtr_menu_write32(h->memory, DISPLAY, DETAIL_DISPLAY);
    h->text(h->context, (XtrPreviewLine){0x8784ca, 0, 12, 0, true});
    if (!record_letter(h, 14, state->initials.letter))
        return (XtrMenuPanelFault){"unsupported native XTR initials glyph", f->pc};
    f->pc = INITIALS_WAIT;
    return (XtrMenuPanelFault){0};
}

static XtrMenuPanelFault poll_initials(XtrMenuPanels *state, XtrCallbackState *f, const XtrMenuPanelHost *h)
{
    XtrInitials *initials = &state->initials;
    const XtrInitialsAction action = xtr_initials_tick(h->memory, initials);
    if (action == XTR_INITIALS_WAITING) return (XtrMenuPanelFault){0};
    if (action == XTR_INITIALS_DONE) {
        prepare_results_background(h);
        h->save_lap_times(h->context);
        return show_results(state, f, h, xtr_post_race_page(h->memory));
    }
    if ((action == XTR_INITIALS_ERASED && !record_letter(h, 15 + initials->entered, ' ')) ||
        !record_letter(h, 14 + initials->entered, initials->letter))
        return (XtrMenuPanelFault){"unsupported native XTR initials glyph", f->pc};
    return (XtrMenuPanelFault){0};
}

static void open_finish(XtrCallbackState *f, const XtrMenuPanelHost *h, XtrFinishScreen screen)
{
    if (screen != XTR_FINISH_AWARD) xtr_menu_write32(h->memory, DISPLAY, MENU_DISPLAY);
    h->call(h->context, RESET_DISPLAY);
    switch (screen) {
    case XTR_FINISH_AWARD: h->art(h->context, XTR_PANEL_CUP_AWARD, 0); break;
    case XTR_FINISH_UNQUALIFIED:
        h->art(h->context, XTR_PANEL_MENU_BACKGROUND, 0);
        h->art(h->context, XTR_PANEL_GAME_OVER, 0);
        break;
    case XTR_FINISH_BONUS: h->art(h->context, XTR_PANEL_BONUS, 0); break;
    }
    h->call(h->context, RESET_INPUT);
    if (screen == XTR_FINISH_AWARD) h->call(h->context, SORT_POINTS);
    const XtrFinishPresentation presentation = xtr_begin_finish_screen(h->memory, screen);
    if (screen == XTR_FINISH_AWARD) h->art(h->context, XTR_PANEL_AWARD_PLACE, presentation.place);
    if (presentation.has_caption) h->text(h->context, presentation.caption);
    f->pc = screen == XTR_FINISH_AWARD ? AWARD_WAIT : screen == XTR_FINISH_BONUS ? BONUS_WAIT : GAME_OVER_WAIT;
}

static void poll_finish(XtrCallbackState *f, const XtrMenuPanelHost *h, XtrFinishScreen screen)
{
    if (!xtr_finish_screen_confirmed(h->memory, screen)) return;
    xtr_close_finish_screen(h->memory, screen);
    h->call(h->context, RESET_DISPLAY);
    h->call(h->context, RESET_INPUT);
    resume_menu(f, h->memory);
}

static void garage_details(const XtrMenuPanelHost *h)
{
    xtr_draw_garage_details(h->memory, h->text, h->context);
}

static void select_garage_driver(XtrCallbackState *f, const XtrMenuPanelHost *h)
{
    const uint32_t driver = xtr_menu_read32(h->memory, XTR_GARAGE_DRIVER);
    h->art(h->context, XTR_PANEL_GARAGE_DRIVER, xtr_menu_read16(h->memory, driver + 2));
    f->a[0] = XTR_GARAGE_MENU;
    h->call(h->context, OPEN_MENU);
    garage_details(h);
}

static void open_garage(XtrCallbackState *f, const XtrMenuPanelHost *h)
{
    h->art(h->context, XTR_PANEL_MENU_BACKGROUND, 0);
    h->call(h->context, RESET_INPUT);
    xtr_open_season_garage(h->memory);
    select_garage_driver(f, h);
    xtr_publish_season_garage(h->memory);
}

static void close_garage(const XtrMenuPanelHost *h)
{
    xtr_preview_leave(h->memory);
    h->call(h->context, RESET_INPUT);
}

static void poll_garage(XtrCallbackState *f, const XtrMenuPanelHost *h)
{
    const XtrGarageAction action = xtr_poll_season_garage(h->memory);
    if (action == XTR_GARAGE_LEAVE) {
        close_garage(h);
        return;
    }
    static const uint32_t target[] = {0, MENU_FIRE, MENU_UP, MENU_DOWN};
    if (target[action]) {
        h->call(h->context, target[action]);
        xtr_menu_start_input_cooldown(h->memory);
        xtr_callback_test(f, 16, 10);
    }
}

XtrMenuPanelFault xtr_menu_panel_step(XtrMenuPanels *state, XtrCallbackState *f, const XtrMenuPanelHost *h)
{
    switch (f->pc) {
    case RESULTS: return open_results(state, f, h);
    case RESULTS_WAIT:
        if (!xtr_results_confirmed(h->memory)) break;
        if (state->result_page == XTR_POST_SEASON_RANKS) return show_results(state, f, h, XTR_POST_STANDINGS);
        xtr_menu_write32(h->memory, DISPLAY, MENU_DISPLAY);
        resume_menu(f, h->memory);
        break;
    case INITIALS_WAIT: return poll_initials(state, f, h);
    case AWARD: open_finish(f, h, XTR_FINISH_AWARD); break;
    case GAME_OVER: open_finish(f, h, XTR_FINISH_UNQUALIFIED); break;
    case BONUS: open_finish(f, h, XTR_FINISH_BONUS); break;
    case AWARD_WAIT: poll_finish(f, h, XTR_FINISH_AWARD); break;
    case GAME_OVER_WAIT: poll_finish(f, h, XTR_FINISH_UNQUALIFIED); break;
    case BONUS_WAIT: poll_finish(f, h, XTR_FINISH_BONUS); break;
    case GARAGE: open_garage(f, h); f->pc = GARAGE_WAIT; break;
    case GARAGE_WAIT:
        poll_garage(f, h);
        if (xtr_menu_read8(h->memory, XTR_GARAGE_DONE)) {
            close_garage(h);
            resume_menu(f, h->memory);
        }
        break;
    case 0x871462: open_garage(f, h); resume_menu(f, h->memory); break;
    case 0x871526: close_garage(h); resume_menu(f, h->memory); break;
    case 0x87157e: poll_garage(f, h); resume_menu(f, h->memory); break;
    case 0x8716ca: garage_details(h); resume_menu(f, h->memory); break;
    case 0x8719c4: case 0x871a02: case 0x871a40: case 0x871a7e: case 0x871ac0: {
        const XtrGarageUpgrade upgrade = f->pc == 0x8719c4 ? XTR_GARAGE_ENGINE : f->pc == 0x871a02 ? XTR_GARAGE_TYRES :
            f->pc == 0x871a40 ? XTR_GARAGE_BRAKES : f->pc == 0x871a7e ? XTR_GARAGE_POINTS : XTR_GARAGE_TURBO;
        if (xtr_buy_season_upgrade(h->memory, upgrade)) garage_details(h);
        resume_menu(f, h->memory);
        break;
    }
    case 0x871b08:
        if (xtr_next_garage_driver(h->memory)) select_garage_driver(f, h);
        resume_menu(f, h->memory);
        break;
    default: return (XtrMenuPanelFault){"unknown XTR menu panel entry", f->pc};
    }
    return (XtrMenuPanelFault){0};
}
