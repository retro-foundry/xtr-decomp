#ifndef XTR_MENU_FLOW_H
#define XTR_MENU_FLOW_H

#include "callback_state.h"
#include "menu_driver.h"
#include "menu_race.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_MENU_DISPATCH_ENTRY = 0x86d926, XTR_MENU_AFTER_CALLBACK = 0x86d932, XTR_MENU_FINISH_PASS = 0x86d95e,
    XTR_MENU_INPUT_ENTRY = 0x86e31e, XTR_MENU_OPEN_ENTRY = 0x86e486, XTR_MENU_UP_ENTRY = 0x86e4da,
    XTR_MENU_DOWN_ENTRY = 0x86e52a, XTR_MENU_DRAW_ENTRY = 0x86e3b4, XTR_TITLE_FIRE_ENTRY = 0x86f686,
    XTR_RESULTS_FIRE_ENTRY = 0x86f788, XTR_AWARD_FIRE_ENTRY = 0x8736ee,
    XTR_DRIVER_OPEN_ENTRY = 0x86fe16, XTR_DRIVER_LEAVE_ENTRY = 0x870186, XTR_DRIVER_MODAL_ENTRY = 0x8701ca,
    XTR_DRIVER_POLL_ENTRY = 0x870260, XTR_DRIVER_COMPUTER_ENTRY = 0x8706d2,
    XTR_DRIVER_START_GRID_ENTRY = 0x8738b8, XTR_DRIVER_START_GRID_RETURN = 0x873928,
    XTR_COMPETITION_OPEN = 0x8737c2, XTR_COMPETITION_AFTER_MUSIC = 0x8737e2, XTR_COMPETITION_OPENED = 0x8737f8,
    XTR_COMPETITION_CLOSE = 0x873824, XTR_COMPETITION_STEP = 0x873862, XTR_COMPETITION_STEP_RETURN = 0x873890,
    XTR_COMPETITION_GRID_RETURN = 0x873896, XTR_COMPETITION_BEGIN_SCRIPT = 0x873fd6,
    XTR_COMPETITION_OPEN_SCRIPT = 0x873fb8, XTR_COMPETITION_SELECT_COURSE = 0x874030,
    XTR_COMPETITION_DRIVERS = 0x873ffe, XTR_COMPETITION_COURSE_PICKER = 0x87405c,
    XTR_COMPETITION_PREVIEW = 0x874090, XTR_COMPETITION_ADVANCE = 0x8740c2,
};

void xtr_dispatch_menu(XtrCallbackState *frame, XtrMenuMemory memory);
XtrMenuInput xtr_menu_input_frame(XtrCallbackState *frame, XtrMenuMemory memory);
void xtr_menu_fire_frame(XtrCallbackState *frame, XtrMenuMemory memory, XtrMenuFireContext context);
bool xtr_menu_cursor_frame(XtrCallbackState *frame, XtrMenuMemory memory, bool open, bool down);

XtrPlayerCountAction xtr_player_count_frame(XtrCallbackState *frame, XtrMenuMemory memory, uint16_t count);
bool xtr_start_driver_grid(XtrCallbackState *frame, XtrMenuMemory memory);
void xtr_finish_computer_driver_list(XtrCallbackState *frame, uint32_t end);
bool xtr_driver_input_frame(XtrCallbackState *frame, XtrMenuMemory memory);
bool xtr_driver_menu_yield(uint32_t address);
bool xtr_driver_menu_frame(XtrCallbackState *frame, XtrMenuMemory memory);

bool xtr_menu_competition_frame(XtrCallbackState *frame, XtrMenuMemory memory);
uint32_t xtr_competition_choice_frame(XtrCallbackState *frame, XtrMenuMemory memory, XtrCompetitionOption option);
void xtr_single_opponents_frame(XtrCallbackState *frame, XtrMenuMemory memory);

#ifdef __cplusplus
}
#endif
#endif
