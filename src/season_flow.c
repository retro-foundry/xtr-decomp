#include "season_flow.h"

#include <string.h>

enum {
    SEASON_TABLE = 0x87c9b8, SEASON_BYTES = 0x4ba, SEASON_INDEX = XTR_SEASON_SETTINGS + 0x62,
    CUP_TABLE = 0x87e614, CUP_BYTES = 0x2f2, COURSE_BYTES = 0x24, HEADER_BYTES = 0x22,
    RANKED = 0x878314, DRIVERS = 8, DRIVER_PRESETS = 0x882e7c, ACTIVE_TUNING = 0x883c3c, TUNING_BYTES = 44,
    MENU_ADJUSTMENT = 0x876a76, DISPLAY = 0x876418, PAD_BYTES = 0x878b36, INPUT_COOLDOWN = 0x878b30,
    CURRENT_CASH = 8, CURRENT_POINTS = 6, TURBO_BOUGHT = 0x18, GARAGE_OPTION_TITLE = 0x877d9d,
    GARAGE_RESERVED = 0x877d14, GARAGE_DIGITS = 0x877db7,
};

static uint8_t *at(XtrMenuMemory m, uint32_t address, uint32_t bytes)
{
    return m.span(m.context, address, bytes);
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

static void set_word(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = at(m, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(XtrMenuMemory m, uint32_t address, uint32_t value)
{
    set_word(m, address, (uint16_t)(value >> 16));
    set_word(m, address + 2, (uint16_t)value);
}

static uint32_t signed_offset(uint32_t value)
{
    value &= 0xffffu;
    return value & 0x8000u ? value - 65536u : value;
}

static void select_cup(XtrMenuMemory m, uint32_t index_pointer)
{
    const uint16_t index = word(m, index_pointer);
    const uint32_t cup = CUP_TABLE + signed_offset((uint32_t)index * CUP_BYTES);
    set_word(m, XTR_SEASON_CUP, index);
    set_long(m, XTR_SEASON_LEG_LIST, index_pointer + 2);
    set_word(m, XTR_SEASON_ROUNDS_LEFT, word(m, cup + 0x20));
    set_long(m, XTR_SEASON_COURSE_LIST, cup + HEADER_BYTES);
    set_long(m, XTR_PREVIEW_COURSE, cup + HEADER_BYTES);
}

void xtr_load_season_schedule(XtrMenuMemory m)
{
    const uint32_t season = SEASON_TABLE + signed_offset((uint32_t)word(m, SEASON_INDEX) * SEASON_BYTES);
    set_word(m, XTR_SEASON_LEGS_LEFT, word(m, season + 0x20));
    select_cup(m, season + HEADER_BYTES);
}

void xtr_begin_season(XtrMenuMemory m, bool bonus)
{
    if (bonus) {
        xtr_load_season_schedule(m);
    } else {
        *at(m, XTR_SEASON_OPENING_RACE, 1) = 0xff;
        *at(m, XTR_SEASON_FINAL_STANDINGS, 1) = 0;
    }
    set_word(m, XTR_SEASON_LEG, 0);
    set_word(m, XTR_SEASON_ROUND, 0);
}

XtrSeasonAfterRound xtr_consume_season_round(XtrMenuMemory m, bool bonus, bool skipped)
{
    const uint16_t rounds = (uint16_t)(word(m, XTR_SEASON_ROUNDS_LEFT) - 1u);
    set_word(m, XTR_SEASON_ROUNDS_LEFT, rounds);
    if (rounds) return (XtrSeasonAfterRound){XTR_SEASON_NEXT_COURSE, !bonus && !skipped};
    const uint16_t legs = (uint16_t)(word(m, XTR_SEASON_LEGS_LEFT) - 1u);
    set_word(m, XTR_SEASON_LEGS_LEFT, legs);
    if (legs) return (XtrSeasonAfterRound){XTR_SEASON_NEXT_CUP, !bonus && !skipped};
    return (XtrSeasonAfterRound){XTR_SEASON_END, false};
}

void xtr_advance_season(XtrMenuMemory m, XtrSeasonProgress progress)
{
    if (progress == XTR_SEASON_NEXT_COURSE) {
        set_long(m, XTR_PREVIEW_COURSE, longword(m, XTR_PREVIEW_COURSE) + COURSE_BYTES);
        set_word(m, XTR_SEASON_ROUND, (uint16_t)(word(m, XTR_SEASON_ROUND) + 1u));
    } else if (progress == XTR_SEASON_NEXT_CUP) {
        select_cup(m, longword(m, XTR_SEASON_LEG_LIST));
        set_word(m, XTR_SEASON_LEG, (uint16_t)(word(m, XTR_SEASON_LEG) + 1u));
        set_word(m, XTR_SEASON_ROUND, 0);
    }
}

bool xtr_season_eligible_award(XtrMenuMemory m)
{
    if (*at(m, XTR_SEASON_SETTINGS + 0x68, 1)) return true;
    for (unsigned i = 0; i < 3; ++i)
        if (word(m, longword(m, RANKED + i * 4u))) return true;
    return false;
}

bool xtr_season_eligible_bonus(XtrMenuMemory m)
{
    if (*at(m, XTR_SEASON_SETTINGS + 0x68, 1)) return true;
    for (unsigned i = 0; i < DRIVERS; ++i) {
        const uint32_t driver = XTR_SEASON_ROSTER + i * XTR_SEASON_DRIVER_BYTES;
        if (word(m, driver) && !*at(m, driver + 0x19, 1)) return true;
    }
    return false;
}

void xtr_season_tune_opponents(XtrMenuMemory m, uint16_t season, uint16_t leg, uint16_t round)
{
    const uint32_t course_presets = SEASON_TABLE + (uint32_t)season * SEASON_BYTES +
                                    0x3a + (uint32_t)leg * 96u + (uint32_t)round * DRIVERS;
    for (unsigned i = 0; i < DRIVERS; ++i) {
        const uint32_t driver = XTR_SEASON_ROSTER + i * XTR_SEASON_DRIVER_BYTES;
        if (word(m, driver)) continue;
        const uint16_t id = word(m, driver + 2);
        const uint8_t preset = *at(m, course_presets + id, 1);
        const uint32_t source = DRIVER_PRESETS + ((uint32_t)preset * DRIVERS + id) * TUNING_BYTES;
        const uint32_t target = ACTIVE_TUNING + (uint32_t)id * TUNING_BYTES;
        memcpy(at(m, target, TUNING_BYTES), at(m, source, TUNING_BYTES), TUNING_BYTES);
    }
}

void xtr_reset_garage_cursor(XtrMenuMemory m)
{
    *at(m, GARAGE_OPTION_TITLE, 1) = 0;
    set_word(m, XTR_GARAGE_MENU + 0x16, 0);
}

void xtr_open_season_garage(XtrMenuMemory m)
{
    const bool visitor = *at(m, XTR_SEASON_SETTINGS + 0x48, 1) != 0;
    const uint16_t first = visitor ? word(m, XTR_SEASON_SETTINGS + 0xa) : 0;
    set_word(m, XTR_GARAGE_COUNT, word(m, XTR_SEASON_SETTINGS + (visitor ? 0xc : 0xa)));
    set_word(m, XTR_GARAGE_SEAT, 0);
    set_long(m, XTR_GARAGE_DRIVER, XTR_SEASON_ROSTER + signed_offset((uint32_t)first * XTR_SEASON_DRIVER_BYTES));
    xtr_reset_garage_cursor(m);
}

void xtr_publish_season_garage(XtrMenuMemory m)
{
    *at(m, GARAGE_RESERVED, 1) = 0;
    *at(m, XTR_GARAGE_DONE, 1) = 0;
    set_long(m, DISPLAY, 0xdf60);
}

XtrGarageAction xtr_poll_season_garage(XtrMenuMemory m)
{
    if (*at(m, XTR_GARAGE_DONE, 1)) return XTR_GARAGE_LEAVE;
    if (word(m, INPUT_COOLDOWN)) return XTR_GARAGE_NONE;
    const uint16_t seat = word(m, XTR_GARAGE_SEAT);
    if (seat >= 4) return XTR_GARAGE_NONE;
    const uint8_t pad = (uint8_t)(longword(m, PAD_BYTES) >> (8u * seat));
    return (pad & 16) ? XTR_GARAGE_FIRE : (pad & 1) ? XTR_GARAGE_UP :
           (pad & 2) ? XTR_GARAGE_DOWN : XTR_GARAGE_NONE;
}

static const struct {
    uint16_t offset, cap, cost;
} upgrades[XTR_GARAGE_UPGRADES] = {
    {0xe, 4, 2300}, {0x10, 4, 1200}, {0x12, 4, 750}, {0x14, 5, 1500}, {0x16, 5, 750},
};

bool xtr_buy_season_upgrade(XtrMenuMemory m, XtrGarageUpgrade upgrade)
{
    if ((unsigned)upgrade >= XTR_GARAGE_UPGRADES || word(m, MENU_ADJUSTMENT)) return false;
    const uint32_t driver = longword(m, XTR_GARAGE_DRIVER);
    if (upgrade == XTR_GARAGE_TURBO && *at(m, driver + TURBO_BOUGHT, 1)) return false;
    const uint32_t property = driver + upgrades[upgrade].offset;
    const uint16_t before = word(m, property);
    const uint32_t cash = longword(m, driver + CURRENT_CASH);
    if (before == upgrades[upgrade].cap || (cash & UINT32_C(0x80000000)) || cash < upgrades[upgrade].cost)
        return false;
    set_long(m, driver + CURRENT_CASH, cash - upgrades[upgrade].cost);
    set_word(m, property, (uint16_t)(before + 1u));
    if (upgrade == XTR_GARAGE_POINTS)
        set_word(m, driver + CURRENT_POINTS, (uint16_t)(word(m, driver + CURRENT_POINTS) + 5u));
    if (upgrade == XTR_GARAGE_TURBO) *at(m, driver + TURBO_BOUGHT, 1) = 0xff;
    return true;
}

bool xtr_next_garage_driver(XtrMenuMemory m)
{
    if (word(m, MENU_ADJUSTMENT)) return false;
    const uint32_t driver = longword(m, XTR_GARAGE_DRIVER);
    const uint32_t tuning = ACTIVE_TUNING + signed_offset((uint32_t)word(m, driver + 2) * TUNING_BYTES);
    set_word(m, tuning + 0x18, word(m, driver + 0xe));
    set_word(m, tuning + 0x1e, word(m, driver + 0x10));
    set_word(m, tuning + 0x20, word(m, driver + 0x12));
    set_long(m, XTR_GARAGE_DRIVER, driver + XTR_SEASON_DRIVER_BYTES);
    const uint16_t next = (uint16_t)(word(m, XTR_GARAGE_SEAT) + 1u);
    if ((next ^ 0x8000u) >= (word(m, XTR_GARAGE_COUNT) ^ 0x8000u)) {
        *at(m, XTR_GARAGE_DONE, 1) = 0xff;
        return false;
    }
    set_word(m, XTR_GARAGE_SEAT, next);
    xtr_reset_garage_cursor(m);
    return true;
}

static void digits(XtrMenuMemory m, uint16_t value)
{
    for (unsigned i = 5; i > 0; --i) {
        *at(m, GARAGE_DIGITS + i - 1, 1) = (uint8_t)('0' + value % 10u);
        value /= 10;
    }
}

bool xtr_draw_season_standings(XtrMenuMemory m, XtrPreviewDraw draw, void *context)
{
    const unsigned count = word(m, XTR_SEASON_SETTINGS + 0xa) + word(m, XTR_SEASON_SETTINGS + 0xc) +
                           (unsigned)word(m, XTR_SEASON_SETTINGS + 0xe);
    if (!count || count > DRIVERS) return false;
    const bool season = word(m, XTR_SEASON_SETTINGS) == 2;
    const bool final = season && *at(m, XTR_SEASON_FINAL_STANDINGS, 1);
    draw(context, (XtrPreviewLine){final ? 0x8783fa : 0x8783e8, 0, 2, 4, true});
    draw(context, (XtrPreviewLine){SEASON_TABLE + (uint32_t)word(m, SEASON_INDEX) * SEASON_BYTES, 0, 3, 2, true});
    draw(context, (XtrPreviewLine){0x87846a, 0, 8, 2, false});
    uint16_t row = 10;
    set_word(m, 0x878312, row);
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t driver = longword(m, RANKED + 4u * i);
        const uint32_t name = 0x878388 + signed_offset(8u * word(m, driver + 2));
        draw(context, (XtrPreviewLine){name, 9, row, word(m, driver) ? 4 : 0, false});
        if (season) {
            digits(m, word(m, driver + CURRENT_POINTS));
            for (unsigned j = 0; j < 4; ++j) {
                uint8_t *ch = at(m, GARAGE_DIGITS + j, 1);
                if (*ch != '0') break;
                *ch = ' ';
            }
            draw(context, (XtrPreviewLine){GARAGE_DIGITS + 2, 18, row, 3, false});
        }
        row += 2;
        set_word(m, 0x878312, row);
    }
    return true;
}

void xtr_draw_garage_details(XtrMenuMemory m, XtrPreviewDraw draw, void *context)
{
    const uint32_t driver = longword(m, XTR_GARAGE_DRIVER);
    draw(context, (XtrPreviewLine){0x877dc6, 0, 2, 4, true});
    *at(m, 0x877dc4, 1) = (uint8_t)(word(m, XTR_GARAGE_SEAT) + '1');
    draw(context, (XtrPreviewLine){0x877dbd, 0, 3, 2, true});
    draw(context, (XtrPreviewLine){0x877da3, 17, 7, 3, false});
    digits(m, word(m, driver + CURRENT_CASH + 2));
    draw(context, (XtrPreviewLine){GARAGE_DIGITS, 26, 7, 3, false});
    draw(context, (XtrPreviewLine){0x877dad, 17, 8, 3, false});
    digits(m, word(m, driver + CURRENT_POINTS));
    draw(context, (XtrPreviewLine){GARAGE_DIGITS, 26, 8, 3, false});
    for (unsigned i = 0; i < XTR_GARAGE_UPGRADES; ++i) {
        const uint32_t scale = i < 3 ? 0x877dd8 : 0x877e00;
        const uint32_t text = scale + signed_offset(8u * word(m, driver + upgrades[i].offset));
        draw(context, (XtrPreviewLine){text, 26, (uint16_t)(20u + i), 0, false});
    }
}
