#ifndef XTR_RACE_DRIVER_NOTICE_H
#define XTR_RACE_DRIVER_NOTICE_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_WRONG_WAY_NOTICE = 10, XTR_WRONG_WAY_TEXT = 9, XTR_WRONG_WAY_ROWS = 1 };

typedef enum { XTR_WRONG_WAY_NO_CHANGE, XTR_WRONG_WAY_SHOW, XTR_WRONG_WAY_HIDE } XtrWrongWayAction;
typedef enum { XTR_NOTICE_TEST_WORD, XTR_NOTICE_COMPARE_WORD, XTR_NOTICE_COMPARE_LONG, XTR_NOTICE_SUBTRACT_WORD } XtrNoticeCondition;

typedef struct {
    uint32_t gate_table, left, right;
    uint16_t heading_gap, gate_offset, player;
    bool extend, checked_heading, prepared_notice;
    XtrNoticeCondition condition;
    XtrWrongWayAction action;
} XtrWrongWayStep;

bool xtr_publish_driver_notice(XtrEffectMemory memory, uint16_t player, uint16_t icon, uint16_t text, uint16_t rows);
bool xtr_remove_driver_notice(XtrEffectMemory memory, uint16_t player, uint16_t *previous);
bool xtr_tick_wrong_way(XtrEffectMemory memory, uint32_t car, bool extend, XtrWrongWayStep *step);

#ifdef __cplusplus
}
#endif
#endif
