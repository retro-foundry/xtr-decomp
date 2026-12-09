#include "frontend_startup.h"
#include "startup_catalog.h"

#include <string.h>

enum {
    ENTROPY_STATE = 0x87bfd0, DISPLAY = 0x876418, NEXT_MENU = 0x876894,
    MENU_MOUSE = 0x87645a, MENU_RESET = 0x8768c7,
    SEASONS = 0x876c7c, CUPS = 0x876ccc,
};

static uint8_t *at(XtrMenuMemory m, uint32_t a, uint32_t n)
{
    return m.span(m.context, a, n);
}

static uint16_t get_word(XtrMenuMemory m, uint32_t a)
{
    const uint8_t *p = at(m, a, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static void put_byte(XtrMenuMemory m, uint32_t a, uint8_t b)
{
    *at(m, a, 1) = b;
}

static void put_word(XtrMenuMemory m, uint32_t a, uint16_t w)
{
    uint8_t *p = at(m, a, 2);
    p[0] = (uint8_t)(w >> 8);
    p[1] = (uint8_t)w;
}

static void put_long(XtrMenuMemory m, uint32_t a, uint32_t l)
{
    put_word(m, a, (uint16_t)(l >> 16));
    put_word(m, a + 2, (uint16_t)l);
}

XtrFrontendRandom xtr_frontend_random(XtrMenuMemory m, uint16_t word, uint16_t limit)
{
    const uint16_t rotated = (uint16_t)((uint32_t)word << 8 | word >> 8);
    const uint32_t sum = (uint32_t)get_word(m, ENTROPY_STATE) + rotated;
    const uint16_t state = (uint16_t)sum;
    put_word(m, ENTROPY_STATE, state);
    /* The callers never divide by zero. The stored word is bounded to 16 bits. */
    return (XtrFrontendRandom){(uint16_t)(state % limit), sum > UINT16_MAX};
}

XtrFrontendRandom xtr_reseed_preferences(XtrMenuMemory m, XtrBootEntropy entropy, void *context)
{
    XtrFrontendRandom seed = xtr_frontend_random(m, entropy(context), UINT16_MAX);
    put_word(m, XTR_BOOT_PREFERENCES + 0x5c, seed.value);
    seed = xtr_frontend_random(m, entropy(context), UINT16_MAX);
    put_word(m, XTR_BOOT_PREFERENCES + 0x5e, seed.value);
    return seed;
}

static void reset_runtime_preferences(XtrMenuMemory m, XtrBootEntropy entropy, void *context)
{
    const uint32_t p = XTR_BOOT_PREFERENCES;
    put_word(m, p, 1);
    put_word(m, p + 2, 0);
    put_word(m, p + 0xa, 1);
    put_word(m, p + 0xc, 0);
    put_word(m, p + 0xe, 7);
    put_long(m, p + 0x38, 0);
    put_word(m, p + 0x3c, 12000);
    put_long(m, p + 0x3e, XTR_BOOT_INPUT_MAP);
    put_word(m, p + 0x42, 0);
    put_long(m, p + 0x44, XTR_BOOT_DISPLAY_PREFS);
    memset(at(m, p + 0x48, 3), 0, 3);
    put_word(m, p + 0x4e, 7);
    put_long(m, p + 0x50, 0x882d6c);
    put_long(m, p + 0x54, 0x883c3c);
    put_long(m, p + 0x58, 0x883d9c);
    put_long(m, p + 0x5c, 0);
    xtr_reseed_preferences(m, entropy, context);
    memset(at(m, p + 0x66, 4), 0, 4);
    put_word(m, p + 0x60, 0);
    put_long(m, p + 0x6e, 0x877f22);
}

void xtr_default_preferences(XtrMenuMemory m, XtrBootEntropy entropy, void *context)
{
    const uint32_t p = XTR_BOOT_PREFERENCES;
    put_word(m, p + 4, 5);
    put_word(m, p + 6, 0x7fff);
    put_byte(m, p + 8, 1);
    put_byte(m, p + 9, 0);
    put_byte(m, p + 0x10, 3);
    put_byte(m, p + 0x11, 0);
    put_word(m, p + 0x12, 0);
    put_long(m, p + 0x14, 0);
    put_word(m, p + 0x4c, 0);
    reset_runtime_preferences(m, entropy, context);
    memset(at(m, p + 0x6a, 3), 0, 3);
}

void xtr_load_preferences(XtrMenuMemory m, XtrBootRead read, XtrBootEntropy entropy, void *context)
{
    read(context, ".preferences", at(m, XTR_BOOT_PREFERENCES, 106), 106);
    read(context, ".extendedprefs", at(m, XTR_BOOT_EXTENDED_PREFS, 106), 106);
    reset_runtime_preferences(m, entropy, context);
    const bool screen = read(context, ".scrprefs", at(m, XTR_BOOT_DISPLAY_PREFS, 1024), 1024);
    put_byte(m, XTR_BOOT_PREFERENCES + 0x42, screen ? 0xff : 0);
    read(context, ".controls", at(m, XTR_BOOT_INPUT_MAP, 56), 56);
    read(context, ".laptimes", at(m, XTR_BOOT_LAP_RECORDS, 9728), 9728);
}

typedef struct {
    uint32_t menu, labels, actions, name, record, stride, pick, back_label, back_action;
} CompetitionMenu;

static void install_competition(XtrMenuMemory m, CompetitionMenu menu, uint16_t count)
{
    put_word(m, menu.menu + 0x18, (uint16_t)(count + 1));
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t label = menu.name + i * 33;
        put_long(m, menu.labels + i * 4, label);
        put_long(m, menu.actions + i * 4, menu.pick);
        const uint8_t *name = at(m, menu.record + i * menu.stride, 32);
        unsigned j = 0;
        for (; j < 32 && name[j]; ++j) put_byte(m, label + 1 + j, name[j]);
        put_byte(m, label + 1 + j, 0);
    }
    put_long(m, menu.labels + 4u * count, menu.back_label);
    put_long(m, menu.actions + 4u * count, menu.back_action);
}

bool xtr_build_competition_menus(XtrMenuMemory m)
{
    const uint16_t seasons = get_word(m, XTR_CATALOG_BASE + 0x52);
    const uint16_t cups = get_word(m, XTR_CATALOG_BASE + 0x54);
    if (seasons > 6 || cups > 12) return false;
    install_competition(m, (CompetitionMenu){SEASONS, 0x876c9c, 0x876cb4, 0x87707c,
        XTR_CATALOG_BASE + XTR_CATALOG_SEASONS, XTR_CATALOG_SEASON_BYTES, 0x86ee4c, 0x877142, 0x86ee8c}, seasons);
    install_competition(m, (CompetitionMenu){CUPS, 0x876cec, 0x876d1c, 0x87715c,
        XTR_CATALOG_BASE + XTR_CATALOG_CUPS, XTR_CATALOG_CUP_BYTES, 0x86eea4, 0x8772e8, 0x86eee0}, cups);
    return true;
}

void xtr_install_menu_art_ids(XtrMenuMemory m)
{
    /* These are art identifiers for the old dispatch ABI, never RAM buffers. */
    put_long(m, 0x8765da, XTR_BOOT_MENU_ART);
    put_long(m, 0x876630, XTR_BOOT_FONT_ART);
    for (uint32_t i = 0; i < 5; ++i) put_long(m, 0x87b5b6 + i * 4, XTR_BOOT_FONT_ART + i * 0xa00);
}

void xtr_clear_menu_input(XtrMenuMemory m)
{
    memset(at(m, 0x878b32, 8), 0, 8);
    memset(at(m, 0x8768c8, 9), 0xff, 9);
}

void xtr_request_first_title(XtrMenuMemory m)
{
    put_word(m, NEXT_MENU, 1);
    put_byte(m, MENU_RESET, 0xff);
}

void xtr_begin_title_screen(XtrMenuMemory m)
{
    put_long(m, 0x8773e4, 0x8773f4);
    put_long(m, 0x8773e8, 0);
    put_word(m, 0x8773ec, 0);
    put_word(m, 0x8773ee, 300);
    put_word(m, 0x8773f0, 256);
    put_byte(m, 0x8773f2, 0);
    put_long(m, DISPLAY, 0xa9a4);
}

void xtr_finish_title_screen(XtrMenuMemory m)
{
    put_long(m, DISPLAY, 0xa918);
    put_word(m, NEXT_MENU, 2);
    put_long(m, MENU_MOUSE, 0);
    put_byte(m, MENU_RESET, 0xff);
}

void xtr_main_menu_ready(XtrMenuMemory m)
{
    put_byte(m, 0x876a7a, 0);
    put_long(m, DISPLAY, 0xcd74);
}
