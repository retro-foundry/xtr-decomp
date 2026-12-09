#include "competition_flow.h"
#include "menu_ram.h"
#include "season_flow.h"
#include "startup_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    BASE = 0x870000, BYTES = 0x20000, SP = 0x88ffc0, STOP = 0x876c34,
    GRID = 0x883d9c, CUP_TABLE = XTR_CATALOG_BASE + XTR_CATALOG_CUPS,
    SEASON_TABLE = XTR_CATALOG_BASE + XTR_CATALOG_SEASONS,
};

#define CHECK(cond) check((cond) != 0, __LINE__, #cond)

static void check(bool ok, unsigned line, const char *expression)
{
    if (ok) return;
    fprintf(stderr, "Competition fixture failed at line %u: %s\n", line, expression);
    exit(EXIT_FAILURE);
}

static uint8_t *checked_span(void *context, uint32_t address, uint32_t count)
{
    CHECK(address >= BASE && (uint64_t)address + count <= BASE + BYTES);
    return (uint8_t *)context + (address - BASE);
}

static void read_asset(XtrMenuMemory m, const char *path, bool season)
{
    FILE *file = fopen(path, "rb");
    CHECK(file);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 0x10000 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *text = malloc((size_t)length);
    CHECK(text && fread(text, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint8_t *catalog = m.span(m.context, XTR_CATALOG_BASE, XTR_CATALOG_BYTES);
    const XtrCatalogText source = {text, (size_t)length};
    CHECK(season ? xtr_catalog_season(catalog, source) : xtr_catalog_cars(catalog, source));
    free(text);
}

typedef struct {
    uint32_t course;
    uint16_t leg, round;
} ExpectedRound;

typedef struct {
    ExpectedRound races[144];
    unsigned count;
} ExpectedRoute;

static void append_rounds(XtrMenuMemory m, ExpectedRoute *route, uint16_t leg, uint16_t cup, bool bonus, bool season)
{
    const uint32_t entry = CUP_TABLE + (uint32_t)cup * XTR_CATALOG_CUP_BYTES;
    const unsigned rounds = xtr_menu_read16(m, entry + 0x20);
    CHECK(rounds && rounds <= 12);
    for (unsigned i = 0; i < rounds; ++i) {
        const uint32_t course = entry + 0x22 + 0x24 * i;
        if (season && bonus != (xtr_menu_read16(m, course + 0x20) == 1)) continue;
        CHECK(route->count < sizeof route->races / sizeof *route->races);
        route->races[route->count++] = (ExpectedRound){course, leg, (uint16_t)i};
    }
}

static ExpectedRoute expected_route(XtrMenuMemory m, uint16_t selection, bool season, unsigned *main_rounds)
{
    ExpectedRoute route = {0};
    if (!season) {
        append_rounds(m, &route, 0, selection, false, false);
        *main_rounds = route.count;
        return route;
    }
    const uint32_t entry = SEASON_TABLE + (uint32_t)selection * XTR_CATALOG_SEASON_BYTES;
    const uint16_t legs = xtr_menu_read16(m, entry + 0x20);
    CHECK(legs && legs <= 12);
    for (unsigned bonus = 0; bonus < 2; ++bonus) {
        for (uint16_t leg = 0; leg < legs; ++leg)
            append_rounds(m, &route, leg, xtr_menu_read16(m, entry + 0x22 + 2u * leg), bonus != 0, true);
        if (!bonus) *main_rounds = route.count;
    }
    return route;
}

static void step(XtrCallbackState *f, XtrMenuMemory m, XtrCompetitionTrace *trace)
{
    bool throttle_latch = false;
    const XtrCompetitionFault fault = xtr_run_competition(f, m, trace, &throttle_latch);
    if (fault.reason) {
        fprintf(stderr, "Competition fixture stopped at %08x: %s\n", (unsigned)fault.address, fault.reason);
        exit(EXIT_FAILURE);
    }
    CHECK(!throttle_latch);
}

static void complete_modal(XtrCallbackState *f, XtrMenuMemory m)
{
    f->pc = xtr_menu_read32(m, f->a[7]);
    f->a[7] += 4;
}

static unsigned traverse(XtrMenuMemory m, uint16_t selection, bool season, bool eliminate)
{
    XtrCallbackState f = {.pc = season ? 0x873984 : 0x87394a};
    XtrCompetitionTrace trace = {0};
    f.a[7] = SP - 4;
    xtr_menu_write32(m, f.a[7], STOP);
    xtr_menu_write16(m, XTR_SEASON_SETTINGS + 0x2, 1);
    xtr_menu_write16(m, XTR_SEASON_SETTINGS + 0xa, 1);
    xtr_menu_write16(m, XTR_SEASON_SETTINGS + 0xc, 0);
    xtr_menu_write16(m, XTR_SEASON_SETTINGS + 0xe, 7);
    xtr_menu_write16(m, XTR_SEASON_SETTINGS + (season ? 0x62 : 0x64), selection);
    xtr_menu_write8(m, XTR_PREVIEW_CANCELLED, 0);
    xtr_menu_write8(m, XTR_SEASON_SETTINGS + 0x4a, 0);
    xtr_menu_write8(m, XTR_SEASON_SETTINGS + 0x68, 0);
    xtr_menu_write16(m, XTR_SEASON_LEG, 0);
    memset(m.span(m.context, XTR_SEASON_ROSTER, 8 * XTR_SEASON_DRIVER_BYTES), 0, 8 * XTR_SEASON_DRIVER_BYTES);
    for (uint16_t i = 0; i < 8; ++i) {
        const uint32_t driver = XTR_SEASON_ROSTER + (uint32_t)i * XTR_SEASON_DRIVER_BYTES;
        xtr_menu_write16(m, driver, i == 0);
        xtr_menu_write16(m, driver + 2, i);
        xtr_menu_write16(m, GRID + 2u * i, i);
        xtr_menu_write16(m, 0x878334 + 2u * i, (uint16_t)(8 - i));
    }
    unsigned main_rounds = 0;
    const ExpectedRoute route = expected_route(m, selection, season, &main_rounds);
    step(&f, m, &trace);
    CHECK(f.pc == STOP && f.a[7] == SP && route.count);
    f.pc = season ? 0x873d1c : 0x873a2a;
    f.a[7] = SP - 4;

    unsigned races = 0, previews = 0, garages = 0, awards = 0, bonus = 0, eliminated = 0, finals = 0;
    for (unsigned transition = 0; transition < 2000 && f.pc != STOP; ++transition) {
        switch (f.pc) {
        case 0x870708: /* Course preview confirmed by the fixture. */
            CHECK(previews < route.count && xtr_menu_read32(m, XTR_PREVIEW_COURSE) == route.races[previews].course);
            ++previews;
            break;
        case 0x8740d6: /* Return an authored race setup with a fixture finishing order. */
            CHECK(races < route.count);
            CHECK(xtr_menu_read32(m, XTR_PREVIEW_COURSE) == route.races[races].course);
            CHECK(xtr_menu_read16(m, XTR_SEASON_ROUND) == route.races[races].round);
            CHECK(xtr_menu_read16(m, XTR_SEASON_LEG) == route.races[races].leg);
            for (uint16_t i = 0; i < 8; ++i)
                xtr_menu_write16(m, GRID + 2u * i, eliminate ? (uint16_t)(7 - i) : i);
            ++races;
            break;
        case 0x8729b2: { /* Exercise production scoring between modal calls. */
            const uint32_t resume = xtr_menu_read32(m, f.a[7]);
            finals += resume == 0x873e2c;
            const uint32_t saved_pc = f.pc;
            f.a[7] -= 4;
            xtr_menu_write32(m, f.a[7], saved_pc);
            f.pc = 0x873042;
            step(&f, m, &trace);
            CHECK(f.pc == saved_pc);
            break;
        }
        case 0x87156a: ++garages; break;
        case 0x8734e0: ++awards; break;
        case 0x873b4c: ++eliminated; break;
        case 0x873c68: ++bonus; break;
        case 0x86d278: break; /* Menu seed service. */
        default:
            step(&f, m, &trace);
            continue;
        }
        complete_modal(&f, m);
    }
    CHECK(f.pc == STOP && f.a[7] == SP);
    CHECK(previews == races);
    if (eliminate) {
        CHECK(races == 1 && eliminated == 1 && !awards && !bonus);
    } else {
        CHECK(races == route.count && awards == 1 && bonus == 1 && !eliminated);
        /* Every bundled season ends its main pass by skipping a bonus
         * slot, after the previous race's garage. The award adds one. */
        CHECK(finals == season && garages == (season ? main_rounds + 1 : 0));
        CHECK(trace.grid_reversals == (season ? main_rounds - 1 : route.count - 1));
        CHECK(trace.presets == (season ? 0 : 7 * route.count));
        CHECK(trace.podium_orders == season);
    }
    return races;
}

int main(int argc, char **argv)
{
    CHECK(argc == 3);
    uint8_t *storage = calloc(1, BYTES);
    CHECK(storage);
    const XtrMenuMemory m = {.context = storage, .span = checked_span};
    read_asset(m, argv[1], true);
    read_asset(m, argv[2], false);
    const uint16_t cups = xtr_menu_read16(m, XTR_CATALOG_BASE + 0x54);
    const uint16_t seasons = xtr_menu_read16(m, XTR_CATALOG_BASE + 0x52);
    CHECK(cups == 6 && seasons == 2);
    unsigned cup_races = 0, season_races = 0;
    for (uint16_t i = 0; i < cups; ++i) cup_races += traverse(m, i, false, false);
    for (uint16_t i = 0; i < seasons; ++i) season_races += traverse(m, i, true, false);
    CHECK(cup_races == 30 && season_races == 30 && traverse(m, 0, false, true) == 1);
    printf("%u Cup rounds and %u Season rounds traversed with fixture results, including bonus courses\n",
           cup_races, season_races);
    free(storage);
    return EXIT_SUCCESS;
}
