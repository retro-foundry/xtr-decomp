#include "post_race.h"

enum {
    PREFS = 0x8785f2, DRIVERS = 0x882d6c, DRIVER_BYTES = 0x22, GRID = 0x883d9c, COURSE = 0x878556,
    DRIVER_NAMES = 0x878388, PLACES = 0x878364, TITLES = 0x878538, POINTS = 0x878334, PAYOUT = 0x878344,
    FINAL_STANDINGS = 0x878564, ROW = 0x878312, TEXT_NUMBER = 0x877db7, HIT_CELL = 0x8784c7,
    ARENA_NAME = 0x877c6f, LAP_RECORD = 0x878560, BINDINGS = 0x877eea,
    INPUT_DELAY = 0x878b30, INPUTS = 0x878b36, FIRE_HELD = 0x876a7b,
    RESULTS_CONFIRMED = 0x877a51, RESULTS_HELD = 0x877a52,
};

static uint8_t *at(XtrMenuMemory m, uint32_t address, uint32_t length)
{
    return m.span(m.context, address, length);
}
static uint16_t word(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = at(m, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}
static uint32_t longword(XtrMenuMemory m, uint32_t address)
{
    return (uint32_t)word(m, address) << 16 | word(m, address + 2);
}
static void write_word(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = at(m, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}
static uint8_t byte(XtrMenuMemory m, uint32_t address)
{
    return *at(m, address, 1);
}

XtrPostRacePage xtr_post_race_page(XtrMenuMemory m)
{
    switch (word(m, PREFS)) {
    case 1: case 3: return XTR_POST_RANKS;
    case 2: return byte(m, FINAL_STANDINGS) ? XTR_POST_STANDINGS : XTR_POST_SEASON_RANKS;
    case 4: return XTR_POST_ARENA;
    default: return XTR_POST_UNSUPPORTED;
    }
}

bool xtr_post_race_may_set_record(XtrMenuMemory m)
{
    const uint16_t mode = word(m, PREFS);
    return mode == 1 || mode == 3;
}

static void number(XtrMenuMemory m, uint16_t n, bool trim)
{
    uint8_t *p = at(m, TEXT_NUMBER, 6);
    for (unsigned i = 5; i > 0; --i) {
        p[i - 1] = (uint8_t)('0' + n % 10);
        n /= 10;
    }
    if (trim)
        for (unsigned i = 0; i < 4 && p[i] == '0'; ++i) p[i] = ' ';
    p[5] = 0;
}

static void time_cells(XtrMenuMemory m, XtrPreviewDraw draw, void *ctx, uint16_t time, uint16_t row)
{
    draw(ctx, (XtrPreviewLine){0x878494, 23, row, 4, false});
    if (!time || time == 0xfff6) {
        draw(ctx, (XtrPreviewLine){0x87848b, 23, row, 4, false});
        return;
    }

    const uint16_t parts[] = {time % 100u, time / 100u % 60u, time / 6000u};
    for (unsigned i = 0; i < 3; ++i) {
        number(m, parts[i], false);
        draw(ctx, (XtrPreviewLine){TEXT_NUMBER + 3, (uint16_t)(29u - 3u * i), row, 0, false});
    }
}

static uint32_t name(XtrMenuMemory m, uint32_t driver)
{
    return DRIVER_NAMES + 8u * word(m, driver + 2);
}

static void race_ranks(XtrMenuMemory m, XtrPostRacePage page, XtrPreviewDraw draw, void *ctx, unsigned count)
{
    draw(ctx, (XtrPreviewLine){0x8783c8, 0, 2, 4, true});
    draw(ctx, (XtrPreviewLine){longword(m, COURSE), 0, 3, 2, true});
    draw(ctx, (XtrPreviewLine){longword(m, TITLES + 4u * (word(m, PREFS) - 1u)), 0, 8, 2, false});
    uint16_t row = 10;
    for (unsigned rank = 0; rank < count; ++rank) {
        const uint32_t driver = DRIVERS + DRIVER_BYTES * word(m, GRID + rank * 2u);
        const bool human = word(m, driver) != 0;
        const bool dnf = human && word(m, driver + 4);
        write_word(m, ROW, row);
        draw(ctx, (XtrPreviewLine){PLACES + 4u * (dnf ? 8 : rank), 0, row, 0, false});
        draw(ctx, (XtrPreviewLine){name(m, driver), 4, row, human ? 4 : 0, false});
        if (page == XTR_POST_SEASON_RANKS) {
            number(m, dnf ? 0 : word(m, POINTS + 2u * rank), true);
            draw(ctx, (XtrPreviewLine){TEXT_NUMBER + 2, 13, row, 3, false});
            number(m, dnf ? 0 : word(m, PAYOUT + 4u * rank + 2), true);
            draw(ctx, (XtrPreviewLine){TEXT_NUMBER, 17, row, 3, false});
        }
        time_cells(m, draw, ctx, word(m, driver + 0xc), row++);
    }
    write_word(m, ROW, row);
}

static void arena_scores(XtrMenuMemory m, XtrPreviewDraw draw, void *ctx, unsigned count)
{
    uint8_t *title = at(m, ARENA_NAME, 33);
    const uint8_t *source = at(m, longword(m, COURSE), 32);
    unsigned chars = 0;
    while (chars < 32 && source[chars]) {
        title[chars] = source[chars];
        ++chars;
    }
    title[chars] = 0;
    const unsigned suffix = chars < 32 ? chars : 31;
    if (suffix && title[suffix - 1] == 'D') title[suffix - 1] = 0;
    draw(ctx, (XtrPreviewLine){0x8783d5, 0, 2, 4, true});
    draw(ctx, (XtrPreviewLine){ARENA_NAME, 0, 3, 2, true});
    draw(ctx, (XtrPreviewLine){0x8784a7, 0, 9, 3, false});
    uint8_t *cell = at(m, HIT_CELL, 3);
    uint16_t row = 10;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t driver = DRIVERS + DRIVER_BYTES * i;
        write_word(m, ROW, row);
        draw(ctx, (XtrPreviewLine){name(m, driver), 0, row, 4, false});
        for (unsigned j = 0; j < 8; ++j) {
            uint16_t style = 1;
            if (j >= count) cell[0] = cell[1] = '-';
            else {
                const uint8_t score = byte(m, driver + 0x1a + j);
                const unsigned magnitude = score & 0x80 ? 256u - score : score;
                style = score & 0x80 ? 2 : 0;
                cell[0] = (uint8_t)('0' + magnitude / 10);
                cell[1] = (uint8_t)('0' + magnitude % 10);
            }
            draw(ctx, (XtrPreviewLine){HIT_CELL, (uint16_t)(8 + 3u * j), row, style, false});
        }
        ++row;
    }
    write_word(m, ROW, row);
}

bool xtr_draw_post_race(XtrMenuMemory m, XtrPostRacePage page, XtrPreviewDraw draw, void *ctx)
{
    unsigned count = word(m, PREFS + 0xa) + word(m, PREFS + 0xc);
    if (page != XTR_POST_ARENA) count += word(m, PREFS + 0xe);
    if (!count || count > 8) return false;
    switch (page) {
    case XTR_POST_RANKS: case XTR_POST_SEASON_RANKS:
        for (unsigned i = 0; i < count; ++i)
            if (word(m, GRID + 2u * i) >= 8) return false;
        race_ranks(m, page, draw, ctx, count);
        return true;
    case XTR_POST_ARENA: arena_scores(m, draw, ctx, count); return true;
    default: return false;
    }
}

void xtr_begin_results_confirm(XtrMenuMemory m)
{
    *at(m, RESULTS_HELD, 1) = 0xff;
    *at(m, RESULTS_CONFIRMED, 1) = 0;
}

bool xtr_results_confirmed(XtrMenuMemory m)
{
    xtr_poll_menu_fire(m, XTR_MENU_RESULTS_FIRE);
    return byte(m, RESULTS_CONFIRMED) != 0;
}

bool xtr_begin_initials(XtrMenuMemory m, XtrInitials *entry)
{
    if (word(m, PREFS + 0x60) || byte(m, PREFS + 0x67) ||
        byte(m, PREFS + 0x69) || byte(m, PREFS + 0x4a)) return false;
    uint16_t best = 0x7fff;
    unsigned player = 0;
    unsigned human_index = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const uint32_t driver = DRIVERS + DRIVER_BYTES * i;
        if (!word(m, driver)) continue;
        const uint16_t lap = word(m, driver + 0xc);
        if (lap < best) {
            best = lap;
            player = human_index;
        }
        ++human_index;
    }
    const uint32_t record = longword(m, LAP_RECORD);
    if (!record || best == 0x7fff || player >= 4 || byte(m, BINDINGS + 14u * player + 3) ||
        (best ^ 0x8000u) >= (word(m, record + 0x24) ^ 0x8000u))
        return false;
    write_word(m, record + 0x24, best);
    for (unsigned i = 0; i < 4; ++i) *at(m, record + 0x20 + i, 1) = 0;
    *at(m, FIRE_HELD, 1) = 0xff;
    write_word(m, INPUT_DELAY, 10);
    *at(m, 0x8784dd, 1) = (uint8_t)('1' + player);
    *entry = (XtrInitials){record, player, 0, 'A'};
    return true;
}

XtrInitialsAction xtr_initials_tick(XtrMenuMemory m, XtrInitials *entry)
{
    if (word(m, INPUT_DELAY)) return XTR_INITIALS_WAITING;
    const unsigned keys = (unsigned)(longword(m, INPUTS) >> (8u * entry->player));
    uint8_t *held = at(m, FIRE_HELD, 1);
    if (keys & 16u) {
        if (*held) return XTR_INITIALS_WAITING;
        if (entry->letter == '[') {
            if (!entry->entered) return XTR_INITIALS_WAITING;
            *at(m, entry->record + 0x20 + --entry->entered, 1) = 0;
            write_word(m, INPUT_DELAY, 10);
            return XTR_INITIALS_ERASED;
        }
        *at(m, entry->record + 0x20 + entry->entered++, 1) = entry->letter;
        if (entry->entered == 3) return XTR_INITIALS_DONE;
        *held = 0xff;
        write_word(m, INPUT_DELAY, 10);
        return XTR_INITIALS_ACCEPTED;
    }
    *held = 0;
    if (keys & 1u) entry->letter = entry->letter == '[' ? 'A' : (uint8_t)(entry->letter + 1);
    else if (keys & 2u) entry->letter = entry->letter == 'A' ? '[' : (uint8_t)(entry->letter - 1);
    else return XTR_INITIALS_WAITING;
    write_word(m, INPUT_DELAY, 10);
    return XTR_INITIALS_LETTER;
}
