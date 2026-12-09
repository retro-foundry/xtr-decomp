#ifndef XTR_MENU_DRIVER_H
#define XTR_MENU_DRIVER_H

#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_DRIVER_COUNT = 8, XTR_DRIVER_PADS = 4,
    XTR_DRIVER_DISPLAY = 0x876418,
    XTR_DRIVER_DONE = 0x877a5c, XTR_DRIVER_FIRST = 0x877aea,
    XTR_DRIVER_LOCAL_COUNT = 0x877aec, XTR_DRIVER_CONFIRMED_COUNT = 0x877aee,
    XTR_DRIVER_SELECTED = 0x877af4, XTR_DRIVER_TAKEN = 0x877b04,
    XTR_DRIVER_CONFIRMED = 0x877b0c, XTR_DRIVER_LINK_FAILED = 0x87856a,
    XTR_DRIVER_LINK_ROLE = 0x87863a, XTR_DRIVER_LINK = 0x87863c,
    XTR_DRIVER_SETTINGS = 0x8785f2, XTR_DRIVER_ROSTER = 0x882d6c, XTR_DRIVER_ROSTER_BYTES = 34,
    XTR_DRIVER_PRESETS = 0x882e7c, XTR_DRIVER_TUNING = 0x883c3c, XTR_DRIVER_TUNING_BYTES = 44,
    XTR_DRIVER_GRID = 0x883d9c,
};

typedef enum {
    XTR_DRIVER_IDLE, XTR_DRIVER_LOCKED, XTR_DRIVER_LEFT, XTR_DRIVER_RIGHT,
    XTR_DRIVER_ACCEPT, XTR_DRIVER_TAKEN_BY_ANOTHER,
} XtrDriverAction;

typedef struct {
    XtrDriverAction action;
    uint8_t slot, driver, was_confirmed;
    uint16_t accepted_total;
    bool done, filled_computer_slots;
    uint32_t computer_end;
} XtrDriverChoice;

typedef struct {
    uint32_t controls;
    uint16_t cooldown, count, first;
    XtrDriverChoice choices[XTR_DRIVER_PADS];
} XtrDriverPoll;

typedef struct {
    uint16_t count, first;
    uint32_t last_marker;
} XtrDriverSetup;

typedef struct {
    uint16_t mode, engine_class, local, linked, requested_opponents, opponents;
    uint8_t engine_override;
    uint32_t begin_mode;
} XtrStartingGrid;

typedef enum {
    XTR_PLAYERS_IGNORE_ADJUSTMENT, XTR_PLAYERS_OPEN_MODES, XTR_PLAYERS_WAIT_FOR_HOST
} XtrPlayerCountAction;

XtrPlayerCountAction xtr_select_player_count(XtrMenuMemory memory, uint16_t count);
bool xtr_driver_setup(XtrMenuMemory memory, XtrDriverSetup *setup);
bool xtr_poll_drivers(XtrMenuMemory memory, XtrDriverPoll *poll);
uint32_t xtr_fill_computer_drivers(XtrMenuMemory memory);
void xtr_leave_driver_menu(XtrMenuMemory memory);
bool xtr_seed_starting_grid(XtrMenuMemory memory, XtrStartingGrid *grid);

#ifdef __cplusplus
}
#endif
#endif
