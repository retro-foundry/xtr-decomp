#include "menu_frontend.h"

enum {
    ACTIVE_CALLBACK = 0x876890, MENU_STATE = 0x876894, STATE_TABLE = 0x876896,
    STOP_MENU = 0x8768c6, TRANSITION_REQUEST = 0x8768c7,
    ACTIVE_MENU = 0x876a72, ADJUSTMENT = 0x876a76, MAIN_FIRE_LATCH = 0x876a7b,
    TITLE_ADVANCE = 0x8773f2, TITLE_TIMER = 0x8773ee, INPUT_COOLDOWN = 0x878b30,
    PRIMARY = 0x878b32, SECONDARY = 0x878b36, DISPLAY = 0x876418,
    RESULTS_CONFIRMED = 0x877a51, RESULTS_HELD = 0x877a52, AWARD_CONFIRMED = 0x8784e0, AWARD_HELD = 0x8784e1,
    LABELS = 0, ACTIONS = 4, DISPLAY_TOKEN = 0x10, SELECTED = 0x16, COUNT = 0x18,
    LABEL_NORMAL = 0, LABEL_DISABLED = 1, LABEL_SELECTED = 2,
    UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, FIRE = 16,
};

static uint8_t *at(XtrMenuMemory m, uint32_t addr, uint32_t bytes)
{
    return m.span(m.context, addr, bytes);
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint16_t word(XtrMenuMemory m, uint32_t addr)
{
    return be16(at(m, addr, 2));
}

static uint32_t longword(XtrMenuMemory m, uint32_t addr)
{
    const uint8_t *p = at(m, addr, 4);
    return (uint32_t)be16(p) << 16 | be16(p + 2);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_word(XtrMenuMemory m, uint32_t addr, uint16_t value)
{
    put16(at(m, addr, 2), value);
}

static void set_long(XtrMenuMemory m, uint32_t addr, uint32_t value)
{
    uint8_t *p = at(m, addr, 4);
    put16(p, (uint16_t)(value >> 16));
    put16(p + 2, (uint16_t)value);
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

uint32_t xtr_menu_callback(XtrMenuMemory m)
{
    return longword(m, ACTIVE_CALLBACK);
}

XtrMenuTransition xtr_menu_transition(XtrMenuMemory m)
{
    uint8_t *take = at(m, TRANSITION_REQUEST, 1);
    XtrMenuTransition next = {.requested = *take};
    if (!next.requested) return next;
    *take = 0;
    next.state = word(m, MENU_STATE);
    if (!next.state) return next;
    const uint32_t slot = STATE_TABLE + 8u * (uint32_t)signed_word((uint16_t)(next.state - 1u));
    next.callback = longword(m, slot);
    next.initializer = longword(m, slot + 4);
    set_long(m, ACTIVE_CALLBACK, next.callback);
    return next;
}

uint8_t xtr_menu_exit_requested(XtrMenuMemory m)
{
    return *at(m, STOP_MENU, 1);
}

static const uint32_t MENU_KEY_SEQUENCES[] = {0x86f3f2, 0x86f401, 0x86f417, 0x86f41e};

void xtr_reset_menu_key_sequences(XtrMenuMemory m)
{
    for (unsigned i = 0; i < sizeof MENU_KEY_SEQUENCES / sizeof *MENU_KEY_SEQUENCES; ++i)
        *at(m, MENU_KEY_SEQUENCES[i], 1) = 0;
}

void xtr_process_menu_raw_key(XtrMenuMemory m, uint8_t key)
{
    /* $86f30c: consume the raw edge once, then run the four authored
     * sequences. The source stores a cursor, length, and key bytes. */
    if (key == UINT8_MAX) return;
    *at(m, 0x8768d0, 1) = UINT8_MAX;
    for (unsigned i = 0; i < sizeof MENU_KEY_SEQUENCES / sizeof *MENU_KEY_SEQUENCES; ++i) {
        uint8_t *sequence = at(m, MENU_KEY_SEQUENCES[i], 2);
        unsigned pos = *sequence;
        const unsigned length = sequence[1];
        if (pos >= length || key != *at(m, MENU_KEY_SEQUENCES[i] + 2u + pos, 1)) {
            *sequence = 0;
            continue;
        }
        if (++pos == length) {
            *sequence = 0;
            *at(m, 0x878658 + i, 1) ^= UINT8_MAX;
        } else *sequence = (uint8_t)pos;
    }
}

static void tick_word(XtrMenuMemory m, uint32_t address)
{
    uint8_t *p = at(m, address, 2);
    const uint16_t old = be16(p);
    if (old) put16(p, (uint16_t)(old - 1u));
}

void xtr_menu_tick_timers(XtrMenuMemory m)
{
    tick_word(m, INPUT_COOLDOWN);
    tick_word(m, TITLE_TIMER);
}

void xtr_menu_start_input_cooldown(XtrMenuMemory m)
{
    set_word(m, INPUT_COOLDOWN, 10);
}

XtrMenuPoll xtr_poll_menu(XtrMenuMemory m)
{
    XtrMenuPoll poll = {.cooldown = word(m, INPUT_COOLDOWN)};
    if (poll.cooldown) return poll;
    poll.controls = longword(m, PRIMARY);
    uint8_t *latch = at(m, MAIN_FIRE_LATCH, 1);
    if (!(poll.controls & FIRE)) *latch = 0;
    if (poll.controls & UP) poll.action = XTR_MENU_UP;
    else if (poll.controls & DOWN) poll.action = XTR_MENU_DOWN;
    else if (poll.controls & LEFT) poll.action = XTR_MENU_LEFT;
    else if (poll.controls & RIGHT) poll.action = XTR_MENU_RIGHT;
    else if (poll.controls & FIRE) {
        poll.held = *latch;
        if (!poll.held) {
            *latch = 0xff;
            poll.action = XTR_MENU_FIRE;
        }
    }
    return poll;
}

XtrMenuFirePoll xtr_poll_menu_fire(XtrMenuMemory m, XtrMenuFireContext context)
{
    XtrMenuFirePoll poll = {.cooldown = word(m, INPUT_COOLDOWN)};
    if (poll.cooldown) return poll;
    const bool title = context == XTR_MENU_TITLE_FIRE, award = context == XTR_MENU_AWARD_FIRE;
    const uint32_t confirm = title ? TITLE_ADVANCE : award ? AWARD_CONFIRMED : RESULTS_CONFIRMED;
    const uint32_t latch = title ? MAIN_FIRE_LATCH : award ? AWARD_HELD : RESULTS_HELD;
    poll.controls = longword(m, PRIMARY);
    if (!title && !(poll.controls & FIRE)) poll.controls = longword(m, SECONDARY);
    uint8_t *held = at(m, latch, 1);
    if (!(poll.controls & FIRE)) {
        *held = 0;
    } else {
        poll.held = *held;
        poll.checked_latch = true;
        if (!poll.held) {
            if (title) *held = 0xff;
            *at(m, confirm, 1) = 0xff;
        }
    }
    return poll;
}

bool xtr_open_menu(XtrMenuMemory m, uint32_t menu, XtrMenuCursor *cursor)
{
    const uint16_t count = word(m, menu + COUNT);
    uint16_t selected = word(m, menu + SELECTED);
    if (!count || count & 0x8000u || selected >= count) return false;
    set_long(m, ACTIVE_MENU, menu);
    set_long(m, DISPLAY, longword(m, menu + DISPLAY_TOKEN));
    const uint32_t labels = longword(m, menu + LABELS);
    uint32_t item = longword(m, labels + 4u * selected);
    const bool disabled = *at(m, item, 1) == LABEL_DISABLED;
    if (disabled) {
        selected = (uint16_t)(count - 1u);
        set_word(m, menu + SELECTED, selected);
        item = longword(m, labels + 4u * selected);
    }
    *at(m, item, 1) = LABEL_SELECTED;
    *cursor = (XtrMenuCursor){.menu = menu, .item = item, .selected = selected, .changed_extend = disabled};
    return true;
}

void xtr_hide_menu_option(XtrMenuMemory m, uint32_t menu, unsigned row)
{
    const uint32_t item = longword(m, longword(m, menu + LABELS) + 4u * row);
    set_word(m, item, LABEL_DISABLED << 8); /* Empty label, skipped by both cursor directions. */
    set_long(m, longword(m, menu + ACTIONS) + 4u * row, 0);
}

bool xtr_move_menu_cursor(XtrMenuMemory m, bool down, XtrMenuCursor *cursor)
{
    const uint32_t menu = longword(m, ACTIVE_MENU);
    const uint16_t count = word(m, menu + COUNT);
    const uint16_t selected = word(m, menu + SELECTED);
    if (!count || count & 0x8000u || selected >= count) return false;
    const uint16_t end = (uint16_t)(count - 1u);
    const uint32_t labels = longword(m, menu + LABELS);
    uint8_t *old = at(m, longword(m, labels + selected * 4u), 1);
    if (*old != LABEL_DISABLED) *old = LABEL_NORMAL;
    if (down && selected == end) set_word(m, menu + SELECTED, 0);
    uint16_t next = !down && !selected ? count : selected;
    for (unsigned i = 0; i <= count; ++i) {
        const bool borrow = !down && !next;
        next = (uint16_t)(down ? next + 1u : next - 1u);
        if (down ? next > end : borrow) next = word(m, menu + SELECTED);
        const uint32_t item = longword(m, labels + 4u * next);
        uint8_t *style = at(m, item, 1);
        if (*style == LABEL_DISABLED) continue;
        *style = LABEL_SELECTED;
        set_word(m, menu + SELECTED, next);
        *cursor = (XtrMenuCursor){menu, item, next, end, borrow, true};
        return true;
    }
    return false;
}

XtrMenuOption xtr_menu_option(XtrMenuMemory m, bool set_adjustment, uint16_t adjustment)
{
    if (set_adjustment) set_word(m, ADJUSTMENT, adjustment);
    else adjustment = word(m, ADJUSTMENT);
    const uint32_t menu = longword(m, ACTIVE_MENU);
    const uint16_t row = word(m, menu + SELECTED);
    const uint32_t options = longword(m, menu + ACTIONS);
    return (XtrMenuOption){menu, longword(m, options + 4u * (uint32_t)signed_word(row)), row, adjustment};
}
