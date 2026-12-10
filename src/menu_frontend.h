#ifndef XTR_MENU_FRONTEND_H
#define XTR_MENU_FRONTEND_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *context;
    uint8_t *(*span)(void *, uint32_t address, uint32_t bytes);
} XtrMenuMemory;

typedef struct {
    uint32_t callback, initializer;
    uint16_t state;
    uint8_t requested;
} XtrMenuTransition;

typedef enum {
    XTR_MENU_IDLE, XTR_MENU_UP, XTR_MENU_DOWN, XTR_MENU_LEFT, XTR_MENU_RIGHT, XTR_MENU_FIRE,
} XtrMenuInput;

typedef struct {
    XtrMenuInput action;
    uint32_t controls;
    uint16_t cooldown;
    uint8_t held;
} XtrMenuPoll;

typedef enum {
    XTR_MENU_TITLE_FIRE, XTR_MENU_RESULTS_FIRE, XTR_MENU_AWARD_FIRE,
} XtrMenuFireContext;

typedef struct {
    uint32_t controls;
    uint16_t cooldown;
    uint8_t held;
    bool checked_latch;
} XtrMenuFirePoll;

typedef struct {
    uint32_t menu, item;
    uint16_t selected, last;
    bool extend, changed_extend;
} XtrMenuCursor;

typedef struct {
    uint32_t menu, callback;
    uint16_t selected, adjustment;
} XtrMenuOption;

uint32_t xtr_menu_callback(XtrMenuMemory memory);
XtrMenuTransition xtr_menu_transition(XtrMenuMemory memory);
uint8_t xtr_menu_exit_requested(XtrMenuMemory memory);
void xtr_menu_tick_timers(XtrMenuMemory memory);
void xtr_menu_start_input_cooldown(XtrMenuMemory memory);
void xtr_reset_menu_key_sequences(XtrMenuMemory memory);
void xtr_process_menu_raw_key(XtrMenuMemory memory, uint8_t key);
XtrMenuPoll xtr_poll_menu(XtrMenuMemory memory);
XtrMenuFirePoll xtr_poll_menu_fire(XtrMenuMemory memory, XtrMenuFireContext context);
bool xtr_open_menu(XtrMenuMemory memory, uint32_t menu, XtrMenuCursor *cursor);
void xtr_hide_menu_option(XtrMenuMemory memory, uint32_t menu, unsigned row);
bool xtr_move_menu_cursor(XtrMenuMemory memory, bool down, XtrMenuCursor *cursor);
XtrMenuOption xtr_menu_option(XtrMenuMemory memory, bool set_adjustment, uint16_t adjustment);

#ifdef __cplusplus
}
#endif
#endif
