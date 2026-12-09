#ifndef XTR_POST_RACE_H
#define XTR_POST_RACE_H

#include "menu_preview.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_POST_RANKS, XTR_POST_SEASON_RANKS, XTR_POST_ARENA, XTR_POST_STANDINGS, XTR_POST_UNSUPPORTED
} XtrPostRacePage;

typedef enum {
    XTR_INITIALS_WAITING, XTR_INITIALS_LETTER, XTR_INITIALS_ACCEPTED, XTR_INITIALS_ERASED, XTR_INITIALS_DONE
} XtrInitialsAction;

typedef struct {
    uint32_t record;
    unsigned player, entered;
    uint8_t letter;
} XtrInitials;

XtrPostRacePage xtr_post_race_page(XtrMenuMemory);
bool xtr_post_race_may_set_record(XtrMenuMemory);
bool xtr_draw_post_race(XtrMenuMemory, XtrPostRacePage, XtrPreviewDraw, void *);
void xtr_begin_results_confirm(XtrMenuMemory);
bool xtr_results_confirmed(XtrMenuMemory);
bool xtr_begin_initials(XtrMenuMemory, XtrInitials *);
XtrInitialsAction xtr_initials_tick(XtrMenuMemory, XtrInitials *);

#ifdef __cplusplus
}
#endif
#endif
