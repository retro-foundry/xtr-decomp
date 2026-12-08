#ifndef XTR_CUP_FLOW_H
#define XTR_CUP_FLOW_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_CUP_FIELD_SIZE = 8, XTR_CUP_QUALIFYING_PLACES = 3 };

typedef struct {
    uint32_t course;
    uint16_t remaining, round;
} XtrCupCursor;

typedef struct {
    bool human;
    bool unfinished;
    bool has_lost;
    uint16_t points;
    uint32_t rank_adjustment;
} XtrCupScore;

typedef enum {
    XTR_CUP_PREVIEW, XTR_CUP_BONUS_INTRO, XTR_CUP_SKIP_COURSE
} XtrCupIntro;

typedef enum {
    XTR_CUP_START, XTR_CUP_CANCEL, XTR_CUP_RESEED
} XtrCupStart;

uint32_t xtr_cup_record_offset(uint16_t cup);
bool xtr_cup_advance(XtrCupCursor *cursor);
XtrCupIntro xtr_cup_intro(uint16_t course_kind, uint16_t preset,
                         bool unrestricted, const XtrCupScore roster[XTR_CUP_FIELD_SIZE]);
XtrCupStart xtr_cup_after_preview(bool cancelled, bool linked);
bool xtr_cup_qualified(uint16_t course_kind, bool unrestricted,
                       const bool humans[XTR_CUP_QUALIFYING_PLACES]);
bool xtr_cup_score(XtrCupScore *driver, unsigned position, uint16_t points, uint32_t adjustment);
unsigned xtr_cup_best_human(const bool humans[XTR_CUP_QUALIFYING_PLACES]);

#ifdef __cplusplus
}
#endif

#endif
