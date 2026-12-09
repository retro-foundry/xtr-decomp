#ifndef XTR_SEASON_FLOW_H
#define XTR_SEASON_FLOW_H

#include "menu_preview.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_SEASON_SETTINGS = 0x8785f2, XTR_SEASON_LEGS_LEFT = 0x87854a,
    XTR_SEASON_ROUNDS_LEFT = 0x87854c, XTR_SEASON_LEG_LIST = 0x87854e,
    XTR_SEASON_COURSE_LIST = 0x878552, XTR_SEASON_ROUND = 0x87855a,
    XTR_SEASON_CUP = 0x87855c, XTR_SEASON_LEG = 0x87855e,
    XTR_SEASON_FINAL_STANDINGS = 0x878564, XTR_SEASON_OPENING_RACE = 0x878565,
    XTR_SEASON_ROSTER = 0x882d6c, XTR_SEASON_DRIVER_BYTES = 0x22,
    XTR_GARAGE_COUNT = 0x877d0c, XTR_GARAGE_SEAT = 0x877d0e, XTR_GARAGE_DRIVER = 0x877d10,
    XTR_GARAGE_DONE = 0x877d15, XTR_GARAGE_MENU = 0x877cb0,
};

typedef enum {
    XTR_SEASON_NEXT_COURSE, XTR_SEASON_NEXT_CUP, XTR_SEASON_END,
} XtrSeasonProgress;

typedef struct {
    XtrSeasonProgress progress;
    bool garage;
} XtrSeasonAfterRound;

typedef enum {
    XTR_GARAGE_NONE, XTR_GARAGE_FIRE, XTR_GARAGE_UP, XTR_GARAGE_DOWN, XTR_GARAGE_LEAVE,
} XtrGarageAction;

typedef enum {
    XTR_GARAGE_ENGINE, XTR_GARAGE_TYRES, XTR_GARAGE_BRAKES, XTR_GARAGE_POINTS, XTR_GARAGE_TURBO,
    XTR_GARAGE_UPGRADES,
} XtrGarageUpgrade;

void xtr_begin_season(XtrMenuMemory memory, bool bonus);
void xtr_load_season_schedule(XtrMenuMemory memory);
XtrSeasonAfterRound xtr_consume_season_round(XtrMenuMemory memory, bool bonus, bool skipped);
void xtr_advance_season(XtrMenuMemory memory, XtrSeasonProgress progress);
bool xtr_season_eligible_award(XtrMenuMemory memory);
bool xtr_season_eligible_bonus(XtrMenuMemory memory);
void xtr_season_tune_opponents(XtrMenuMemory memory, uint16_t season, uint16_t leg, uint16_t round);
bool xtr_draw_season_standings(XtrMenuMemory memory, XtrPreviewDraw draw, void *context);

void xtr_open_season_garage(XtrMenuMemory memory);
void xtr_publish_season_garage(XtrMenuMemory memory);
void xtr_reset_garage_cursor(XtrMenuMemory memory);
XtrGarageAction xtr_poll_season_garage(XtrMenuMemory memory);
bool xtr_buy_season_upgrade(XtrMenuMemory memory, XtrGarageUpgrade upgrade);
bool xtr_next_garage_driver(XtrMenuMemory memory);
void xtr_draw_garage_details(XtrMenuMemory memory, XtrPreviewDraw draw, void *context);

#ifdef __cplusplus
}
#endif
#endif
