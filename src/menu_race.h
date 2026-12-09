#ifndef XTR_MENU_RACE_H
#define XTR_MENU_RACE_H

#include <stdbool.h>
#include "menu_frontend.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_MENU_REGISTER_COURSE,
    XTR_MENU_LOAD_RACE_MODULE,
    XTR_MENU_RELEASE_DISPLAY,
    XTR_MENU_MARK_RACE_PENDING,
    XTR_MENU_RESET_RACE_INPUT,
    XTR_MENU_RELEASE_COURSE,
    XTR_MENU_ALLOCATE_DISPLAY,
    XTR_MENU_RESTORE_DISPLAY,
    XTR_MENU_RACE_REPORTED_ERROR,
    XTR_MENU_NOTIFY_LINK_ERROR
} XtrMenuRaceOperation;

/* The adapter returns whether the checked operation succeeded, or the
 * boolean value of a status query. Other operations ignore the result. */
typedef bool (*XtrMenuRaceService)(void *context, XtrMenuRaceOperation operation);

typedef enum {
    XTR_MENU_RACE_RETURNED,
    XTR_MENU_RACE_ERROR_NOTICE,
    XTR_MENU_RACE_NO_DISPLAY
} XtrMenuRaceExit;

enum {
    XTR_ARENA_MENU = 0x876dd0, XTR_RACE_MODE_MENU = 0x876c34,
    XTR_MENU_OPTION_STEP = 0x876a76, XTR_ARENA_LIMIT = 0x8785f8,
};

typedef struct {
    uint16_t previous, step, limit;
    bool changed;
} XtrArenaLimitAdjustment;

bool xtr_menu_prepare_race(XtrMenuRaceService service, void *context);
XtrMenuRaceExit xtr_menu_restore_after_race(XtrMenuRaceService service, void *context);
uint16_t xtr_limit_single_opponents(XtrMenuMemory memory, uint16_t *capacity);
bool xtr_begin_arena_selection(XtrMenuMemory memory);
XtrArenaLimitAdjustment xtr_adjust_arena_limit(XtrMenuMemory memory);
uint32_t xtr_arena_limit_caption(XtrMenuMemory memory);
void xtr_seed_course_picker(XtrMenuMemory memory);
uint32_t xtr_reopen_course_picker(XtrMenuMemory memory, bool arena);

#ifdef __cplusplus
}
#endif

#endif
