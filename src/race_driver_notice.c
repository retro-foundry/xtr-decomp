#include "race_driver_notice.h"

enum {
    CAR_LOCAL_VIEW = 0x1a, CAR_ID = 0x32, CAR_BODY_HEADING = 0x5d,
    CAR_CHECKPOINT = 0xae, CAR_FINISHED = 0xb2, CAR_WRONG_WAY = 0xb6, CAR_WRONG_TIMER = 0xb8,
    RACE_MODE = 0x8e1540, RACE_FIELD = 0x8e14b6, TRACK_GATES = 0x8e1fb6, GATE_COUNT = 0x8e1f9e,
    SPLIT_VIEW = 0x8e1416, FIRST_LOCAL = 0x8e1418,
    NOTICE_BASE = 0x90f9a8, NOTICE_SLOTS = 8, NOTICE_BYTES = 8,
    RECORD_NOTICE_VIEW = 0x90fa08, RECORD_NOTICE_TIMER = 0x90fa0a,
};

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static int32_t signed_word(uint16_t v)
{
    return v & 0x8000u ? (int32_t)v - 65536 : v;
}

bool xtr_publish_driver_notice(XtrEffectMemory memory, uint16_t player, uint16_t icon, uint16_t text, uint16_t rows)
{
    if (icon & 0x8000u) return true;
    if (player >= NOTICE_SLOTS) return false;
    uint8_t *notice = span(memory, NOTICE_BASE + NOTICE_BYTES * player, NOTICE_BYTES);
    set_word(notice, icon);
    set_word(notice + 2, text);
    set_word(notice + 4, rows);
    set_word(notice + 6, player);
    return true;
}

bool xtr_remove_driver_notice(XtrEffectMemory memory, uint16_t player, uint16_t *previous)
{
    *previous = player;
    if (player & 0x8000u) return true;
    if (player >= NOTICE_SLOTS) return false;
    uint8_t *notice = span(memory, NOTICE_BASE + NOTICE_BYTES * player, 2);
    *previous = word(notice);
    if (!(*previous & 0x8000u)) set_word(notice, UINT16_MAX);
    return true;
}

static void test_word(XtrWrongWayStep *step, uint16_t value)
{
    step->condition = XTR_NOTICE_TEST_WORD;
    step->left = value;
}

static uint16_t tick_timer(uint8_t *car, XtrWrongWayStep *step)
{
    const uint16_t before = word(car + CAR_WRONG_TIMER);
    set_word(car + CAR_WRONG_TIMER, (uint16_t)(before - 1u));
    step->condition = XTR_NOTICE_SUBTRACT_WORD;
    step->left = before;
    step->right = 1;
    step->extend = before == 0;
    return (uint16_t)(before - 1u);
}

static uint16_t prepare_notice(XtrEffectMemory memory, const uint8_t *car, XtrWrongWayStep *step)
{
    step->prepared_notice = true;
    step->player = word(car + CAR_ID);
    if (word(span(memory, SPLIT_VIEW, 2))) {
        const uint16_t first = word(span(memory, FIRST_LOCAL, 2));
        step->extend = step->player < first;
        step->player = (uint16_t)(step->player - first);
    }
    return word(span(memory, NOTICE_BASE + (uint32_t)(signed_word(step->player) * NOTICE_BYTES), 2));
}

static bool tick_wrong(uint8_t *car, XtrEffectMemory memory, XtrWrongWayStep *step)
{
    const uint8_t phase = car[CAR_WRONG_WAY];
    if (!phase || (phase & 0x80u)) {
        set_word(car + CAR_WRONG_TIMER, phase ? UINT16_MAX : 50);
        car[CAR_WRONG_WAY] = 1;
        test_word(step, 1);
        return true;
    }
    const uint16_t timer = tick_timer(car, step);
    if (signed_word((uint16_t)step->left) > 1) return true;
    if (!(timer & 0x8000u)) {
        const uint16_t visible = prepare_notice(memory, car, step);
        set_word(car + CAR_WRONG_TIMER, 1);
        test_word(step, visible);
        if (!(visible & 0x8000u)) return true;
        const uint16_t record_owner = word(span(memory, RECORD_NOTICE_VIEW, 2));
        step->condition = XTR_NOTICE_COMPARE_WORD;
        step->left = step->player;
        step->right = record_owner;
        if (record_owner == step->player) {
            const uint16_t record_timer = word(span(memory, RECORD_NOTICE_TIMER, 2));
            test_word(step, record_timer);
            if (record_timer) return true;
        }
        if (!xtr_publish_driver_notice(memory, step->player, XTR_WRONG_WAY_NOTICE, XTR_WRONG_WAY_TEXT, XTR_WRONG_WAY_ROWS))
            return false;
        step->action = XTR_WRONG_WAY_SHOW;
    }
    set_word(car + CAR_WRONG_TIMER, UINT16_MAX);
    test_word(step, UINT16_MAX);
    return true;
}

static bool tick_correct(uint8_t *car, XtrEffectMemory memory, XtrWrongWayStep *step)
{
    const uint8_t phase = car[CAR_WRONG_WAY];
    if (!phase) {
        test_word(step, 0);
        return true;
    }
    if (!(phase & 0x80u)) {
        car[CAR_WRONG_WAY] = 0;
        const uint16_t timer = word(car + CAR_WRONG_TIMER);
        test_word(step, timer);
        if (!(timer & 0x8000u)) return true;
        car[CAR_WRONG_WAY] = 0xff;
        set_word(car + CAR_WRONG_TIMER, 25);
    }

    const uint16_t time = tick_timer(car, step);
    if (!(time & 0x8000u)) return true;
    car[CAR_WRONG_WAY] = 0;
    const uint16_t visible = prepare_notice(memory, car, step);
    step->condition = XTR_NOTICE_COMPARE_WORD;
    step->left = XTR_WRONG_WAY_NOTICE;
    step->right = visible;
    if (visible != XTR_WRONG_WAY_NOTICE) return true;

    uint16_t cleared;
    if (!xtr_remove_driver_notice(memory, step->player, &cleared)) return false;
    test_word(step, cleared);
    step->action = XTR_WRONG_WAY_HIDE;
    return true;
}

bool xtr_tick_wrong_way(XtrEffectMemory memory, uint32_t driver, bool extend, XtrWrongWayStep *step)
{
    uint8_t *car = span(memory, driver, CAR_WRONG_TIMER + 2);
    *step = (XtrWrongWayStep){.extend = extend};
    if (!word(car + CAR_LOCAL_VIEW)) return true;
    test_word(step, word(car + CAR_FINISHED));
    if (step->left) return true;
    test_word(step, word(span(memory, RACE_MODE, 2)));
    if (step->left & 0x8000u) return true;
    const uint32_t field = longword(span(memory, RACE_FIELD, 4));
    if ((field & UINT32_C(0x80000000)) || field < 200) {
        step->condition = XTR_NOTICE_COMPARE_LONG;
        step->left = field;
        step->right = 200;
        return true;
    }

    uint16_t previous = (uint16_t)(word(car + CAR_CHECKPOINT) - 1u);
    if (previous & 0x8000u) previous = (uint16_t)(word(span(memory, GATE_COUNT, 2)) - 1u);
    step->gate_offset = (uint16_t)(previous * 2u);
    step->gate_table = longword(span(memory, TRACK_GATES, 4));
    const uint16_t course = word(span(memory, step->gate_table + 4u + (uint32_t)(signed_word(step->gate_offset) * 8), 2));
    const uint16_t heading = word(car + CAR_BODY_HEADING) >> 2;
    const uint16_t delta = (uint16_t)(heading - course);
    step->checked_heading = true;
    step->extend = heading < course || (delta & 0x8000u);
    step->heading_gap = delta & 0x8000u ? (uint16_t)(0u - delta) : delta;
    const int32_t gap = signed_word(step->heading_gap);
    return gap >= 200 && gap <= 520 ? tick_wrong(car, memory, step) : tick_correct(car, memory, step);
}
