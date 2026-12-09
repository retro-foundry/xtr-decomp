#include "menu_driver.h"

#include <string.h>

enum {
    MENU_STATE = 0x876894, TRANSITION_REQUEST = 0x8768c7, PREVIEW_ACTIVE = 0x87645a,
    INPUT_COOLDOWN = 0x878b30, PAD_BYTES = 0x878b36,
    SETTINGS = XTR_DRIVER_SETTINGS, FIRST_GROUP = SETTINGS + 0xa, SECOND_GROUP = SETTINGS + 0xc,
    COMPUTER_COUNT = SETTINGS + 0xe, START_MODE_TABLE = 0x87393a,
    MENU_STEP = 0x876a76, CLOSE_MENU = 0x876a7a,
    CUP_LABEL = 0x87702e, SEASON_LABEL = 0x877038, ARENA_LABEL = 0x877052,
    LEFT = 4, RIGHT = 8, FIRE = 16,
};

static uint8_t *at(XtrMenuMemory m, uint32_t addr, uint32_t size)
{
    return m.span(m.context, addr, size);
}

static uint16_t word(XtrMenuMemory m, uint32_t addr)
{
    const uint8_t *p = at(m, addr, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(XtrMenuMemory m, uint32_t addr)
{
    return (uint32_t)word(m, addr) << 16 | word(m, addr + 2);
}

static void set_word(XtrMenuMemory m, uint32_t addr, uint16_t value)
{
    uint8_t *p = at(m, addr, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(XtrMenuMemory m, uint32_t addr, uint32_t value)
{
    set_word(m, addr, (uint16_t)(value >> 16));
    set_word(m, addr + 2, (uint16_t)value);
}

static void asset_views(XtrMenuMemory m, uint32_t base, uint32_t table,
                        uint32_t stride, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        set_long(m, table + 4 * i, base + stride * i);
}

XtrPlayerCountAction xtr_select_player_count(XtrMenuMemory m, uint16_t count)
{
    if (word(m, MENU_STEP)) return XTR_PLAYERS_IGNORE_ADJUSTMENT;
    const uint8_t role = *at(m, XTR_DRIVER_LINK_ROLE, 1);
    const bool link = *at(m, XTR_DRIVER_LINK, 1) != 0;
    set_word(m, FIRST_GROUP, role ? 0 : count);
    set_word(m, SECOND_GROUP, role ? count : 0);
    *at(m, ARENA_LABEL, 1) = count == 1 && !link;
    *at(m, CUP_LABEL, 1) = link;
    *at(m, SEASON_LABEL, 1) = link;
    if (link && role == 1) {
        *at(m, CLOSE_MENU, 1) = 0xff;
        set_word(m, MENU_STATE, 3);
        return XTR_PLAYERS_WAIT_FOR_HOST;
    }
    return XTR_PLAYERS_OPEN_MODES;
}

bool xtr_driver_setup(XtrMenuMemory m, XtrDriverSetup *setup)
{
    const bool second = *at(m, XTR_DRIVER_LINK_ROLE, 1) != 0;
    const uint16_t first = second ? word(m, FIRST_GROUP) : 0;
    const uint16_t count = word(m, second ? SECOND_GROUP : FIRST_GROUP);
    if (!count || count > XTR_DRIVER_PADS || first + count > XTR_DRIVER_COUNT) return false;

    set_word(m, XTR_DRIVER_FIRST, first);
    set_word(m, XTR_DRIVER_LOCAL_COUNT, count);
    set_word(m, XTR_DRIVER_CONFIRMED_COUNT, 0);
    set_long(m, 0x877af0, XTR_DRIVER_SELECTED + 2u * first);
    for (unsigned i = 0; i < XTR_DRIVER_COUNT; ++i) {
        *at(m, XTR_DRIVER_TAKEN + i, 1) = 0;
        *at(m, XTR_DRIVER_CONFIRMED + i, 1) = 0;
    }
    // The initializer's byte displacement and the poller's word index are
    // deliberately different in the original linked-player branch.
    for (uint16_t i = 0; i < count; ++i)
        set_word(m, XTR_DRIVER_SELECTED + first + 2u * i, i);

    const uint32_t markers = longword(m, 0x8766ca);
    asset_views(m, markers + 8, 0x877a5e, 0xe0, XTR_DRIVER_COUNT);
    asset_views(m, longword(m, 0x8766e8), 0x877a7e, 0x9c0, XTR_DRIVER_COUNT + 1);
    asset_views(m, longword(m, 0x876702), 0x877aa2, 0x1400, XTR_DRIVER_COUNT + 1);
    asset_views(m, longword(m, 0x876756), 0x877ac6, 0x500, XTR_DRIVER_COUNT + 1);

    *at(m, XTR_DRIVER_DONE, 1) = 0;
    set_long(m, XTR_DRIVER_DISPLAY, 0xd66c);
    *setup = (XtrDriverSetup){count, first, markers + 7u * 0xe0};
    return true;
}

uint32_t xtr_fill_computer_drivers(XtrMenuMemory m)
{
    const uint16_t humans = (uint16_t)(word(m, FIRST_GROUP) + word(m, SECOND_GROUP));
    const uint32_t index = humans & 0x8000u ? (uint32_t)humans - 65536u : humans;
    uint32_t out = XTR_DRIVER_SELECTED + 2u * index;
    for (uint16_t driver = 0; driver < XTR_DRIVER_COUNT; ++driver) {
        if (*at(m, XTR_DRIVER_TAKEN + driver, 1)) continue;
        set_word(m, out, driver);
        out += 2;
    }
    return out;
}

static void accept(XtrMenuMemory m, XtrDriverChoice *pick, uint16_t count)
{
    uint8_t *taken = at(m, XTR_DRIVER_TAKEN + pick->driver, 1);
    if (*taken) {
        pick->action = XTR_DRIVER_TAKEN_BY_ANOTHER;
        return;
    }
    *taken = 0xff;
    *at(m, XTR_DRIVER_CONFIRMED + pick->slot, 1) = 0xff;
    pick->accepted_total = (uint16_t)(word(m, XTR_DRIVER_CONFIRMED_COUNT) + 1u);
    set_word(m, XTR_DRIVER_CONFIRMED_COUNT, pick->accepted_total);
    pick->done = pick->accepted_total == count;
    if (!pick->done) return;

    *at(m, XTR_DRIVER_DONE, 1) = 0xff;
    pick->filled_computer_slots = !*at(m, XTR_DRIVER_LINK, 1) || *at(m, XTR_DRIVER_LINK_ROLE, 1) == 1;
    if (pick->filled_computer_slots)
        pick->computer_end = xtr_fill_computer_drivers(m);
}

bool xtr_poll_drivers(XtrMenuMemory m, XtrDriverPoll *poll)
{
    *poll = (XtrDriverPoll){.cooldown = word(m, INPUT_COOLDOWN)};
    if (poll->cooldown) return true;
    poll->controls = longword(m, PAD_BYTES);
    poll->count = word(m, XTR_DRIVER_LOCAL_COUNT);
    poll->first = word(m, XTR_DRIVER_FIRST);
    if (poll->count > XTR_DRIVER_PADS || poll->first >= XTR_DRIVER_COUNT ||
        poll->first + poll->count > XTR_DRIVER_COUNT) return false;

    // Each pad's high-priority action wins. Even a second pad in the same
    // poll sees earlier selections, while the cooldown gates the next poll.
    unsigned local_players = poll->count ? poll->count : 1;
    for (unsigned i = 0; i < local_players; ++i) {
        XtrDriverChoice *pick = &poll->choices[i];
        pick->slot = (uint8_t)(poll->first + i);
        pick->was_confirmed = *at(m, XTR_DRIVER_CONFIRMED + pick->slot, 1);
        if (pick->was_confirmed) {
            pick->action = XTR_DRIVER_LOCKED;
            continue;
        }
        const uint8_t pad = (uint8_t)(poll->controls >> (8 * i));
        if (!(pad & (FIRE | LEFT | RIGHT))) continue;
        const uint32_t selected = XTR_DRIVER_SELECTED + 2u * pick->slot;
        const uint16_t driver = word(m, selected);
        if (pad & FIRE) {
            if (driver >= XTR_DRIVER_COUNT) return false;
            pick->action = XTR_DRIVER_ACCEPT;
            pick->driver = (uint8_t)driver;
            accept(m, pick, poll->count);
        } else {
            const bool left = (pad & LEFT) != 0;
            const unsigned advance = left ? XTR_DRIVER_COUNT - 1 : 1;
            unsigned next = driver;
            unsigned attempts = 0;
            do {
                if (++attempts > XTR_DRIVER_COUNT) return false;
                next = (next + advance) & (XTR_DRIVER_COUNT - 1);
            } while (*at(m, XTR_DRIVER_TAKEN + next, 1));
            pick->action = left ? XTR_DRIVER_LEFT : XTR_DRIVER_RIGHT;
            pick->driver = (uint8_t)next;
            set_word(m, selected, (uint16_t)next);
        }
        xtr_menu_start_input_cooldown(m);
    }
    return true;
}

void xtr_leave_driver_menu(XtrMenuMemory m)
{
    *at(m, TRANSITION_REQUEST, 1) = 0xff;
    set_word(m, MENU_STATE, 3);
    set_long(m, XTR_DRIVER_DISPLAY, 0xa918);
    set_long(m, PREVIEW_ACTIVE, 0);
}

bool xtr_seed_starting_grid(XtrMenuMemory m, XtrStartingGrid *grid)
{
    enum { COMPUTER = 0, LOCAL = 1, LINKED = 2 };
    const uint16_t mode = word(m, SETTINGS);
    const uint16_t local = word(m, FIRST_GROUP), linked = word(m, SECOND_GROUP);
    const unsigned humans = (unsigned)local + linked;
    if (mode < 1 || mode > 4 || humans > XTR_DRIVER_COUNT) return false;

    uint16_t selected[XTR_DRIVER_COUNT];
    for (unsigned seat = 0; seat < XTR_DRIVER_COUNT; ++seat) {
        selected[seat] = word(m, XTR_DRIVER_SELECTED + 2u * seat);
        if (seat < humans && selected[seat] >= XTR_DRIVER_COUNT) return false;
    }

    const bool stock_tuning = *at(m, SETTINGS + 9, 1) != 0;
    const uint8_t engine_override = *at(m, SETTINGS + 0x67, 1);
    for (unsigned seat = 0; seat < XTR_DRIVER_COUNT; ++seat) {
        const uint32_t driver = XTR_DRIVER_ROSTER + seat * XTR_DRIVER_ROSTER_BYTES;
        const uint16_t type = seat < local ? LOCAL : seat < humans ? LINKED : COMPUTER;
        memset(at(m, driver, XTR_DRIVER_ROSTER_BYTES), 0, XTR_DRIVER_ROSTER_BYTES);
        set_word(m, driver, type);
        set_word(m, driver + 2, selected[seat]);
        if (type == COMPUTER) continue;

        // Working tuning is indexed by character, not the seat's roster index.
        const unsigned offset = selected[seat] * XTR_DRIVER_TUNING_BYTES;
        const uint32_t tuning = XTR_DRIVER_TUNING + offset;
        const uint32_t preset = XTR_DRIVER_PRESETS + (stock_tuning ? 0 : offset);
        memcpy(at(m, tuning, XTR_DRIVER_TUNING_BYTES),
               at(m, preset, XTR_DRIVER_TUNING_BYTES), XTR_DRIVER_TUNING_BYTES);
        const uint16_t upgrades = mode == 2 ? 0 : 2;
        set_word(m, tuning + 0x18, engine_override ? 4 : upgrades);
        set_word(m, tuning + 0x1e, upgrades);
        set_word(m, tuning + 0x20, upgrades);
    }

    const uint16_t requested = word(m, COMPUTER_COUNT);
    const uint16_t slots = (uint16_t)(XTR_DRIVER_COUNT - humans);
    uint16_t opponents = requested;
    // The FrontEnd uses a signed clamp, followed by the grid's unsigned limit.
    if ((requested ^ 0x8000u) > (slots ^ 0x8000u)) {
        opponents = slots;
        set_word(m, COMPUTER_COUNT, opponents);
    }
    memset(at(m, XTR_DRIVER_GRID, 2 * XTR_DRIVER_COUNT), 0, 2 * XTR_DRIVER_COUNT);
    unsigned place = 0;
    for (unsigned seat = humans; seat < XTR_DRIVER_COUNT && place < opponents; ++seat)
        set_word(m, XTR_DRIVER_GRID + 2u * place++, (uint16_t)seat);
    for (unsigned seat = 0; seat < humans; ++seat)
        set_word(m, XTR_DRIVER_GRID + 2u * place++, (uint16_t)seat);

    *grid = (XtrStartingGrid){
        .mode = mode, .engine_class = word(m, SETTINGS + 2),
        .local = local, .linked = linked, .requested_opponents = requested, .opponents = opponents,
        .engine_override = engine_override, .begin_mode = longword(m, START_MODE_TABLE + 4u * (mode - 1)),
    };
    return true;
}
