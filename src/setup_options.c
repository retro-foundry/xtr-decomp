#include "setup_options.h"
#include "frontend_startup.h"
#include "race_sound_transport.h"
#include "startup_catalog.h"
#include <string.h>

enum {
    PREFS = XTR_BOOT_PREFERENCES,
    MODULE_COUNT = XTR_CATALOG_BASE + XTR_CATALOG_MODULE_COUNT, BANK_NAMES = 0x88400c,
    MODULE_NAMES = XTR_CATALOG_BASE + XTR_CATALOG_MODULES,
    ON_OFF = 0x8773ba, YES_NO = 0x8773c4, RANDOM_MODULE = 0x876fa6,
    LAPS_TEXT = 0x876f63, BANK_TEXT = 0x876f81, MODULE_TEXT = 0x876f98,
    LAPS = PREFS + 4, WEAPONS = PREFS + 8, EQUAL = PREFS + 9, AUDIO = PREFS + 0x10,
    MODULE_CHOICE = PREFS + 0x12, ADAPTOR = PREFS + 0x6a, SAVE_TIMES = PREFS + 0x6b, SAVE_SETUP = PREFS + 0x6c,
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

static void write_word(XtrMenuMemory m, uint32_t address, uint16_t value)
{
    uint8_t *p = at(m, address, 2);
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

static uint32_t bit_address(XtrSetupOption option)
{
    switch (option) {
    case XTR_SETUP_EFFECTS: return AUDIO;
    case XTR_SETUP_WEAPONS: return WEAPONS;
    case XTR_SETUP_EQUAL: return EQUAL;
    case XTR_SETUP_ADAPTOR: return ADAPTOR;
    case XTR_SETUP_AUTOSAVE_TIMES: return SAVE_TIMES;
    case XTR_SETUP_AUTOSAVE_SETUP: return SAVE_SETUP;
    default: return 0;
    }
}

XtrSetupChange xtr_setup_adjust(XtrMenuMemory m, XtrSetupOption option, uint16_t step)
{
    const uint32_t bit = bit_address(option);
    if (bit) {
        const uint8_t mask = option == XTR_SETUP_EFFECTS ? XTR_SFX_ENABLED : 1;
        uint8_t *p = at(m, bit, 1);
        const bool before = (*p & mask) != 0;
        *p ^= mask;
        return (XtrSetupChange){before, !before, XTR_SETUP_BIT};
    }
    if (option == XTR_SETUP_LAPS) {
        const uint16_t before = word(m, LAPS);
        int32_t laps = signed_word((uint16_t)(before + step));
        laps = laps < 3 ? 3 : laps > 9 ? 9 : laps;
        write_word(m, LAPS, (uint16_t)laps);
        return (XtrSetupChange){before, (uint16_t)laps, XTR_SETUP_VALUE};
    }
    if (option == XTR_SETUP_BANK) {
        const uint16_t before = word(m, XTR_SETUP_SOUND_BANK), count = word(m, XTR_SETUP_SOUND_BANK_COUNT);
        int32_t bank = signed_word((uint16_t)(before + step));
        if (bank < 0) bank = 0;
        const bool above = bank >= count;
        if (above) bank = (int32_t)count - 1;
        write_word(m, XTR_SETUP_SOUND_BANK, (uint16_t)bank);
        return (XtrSetupChange){before, (uint16_t)bank, above ? XTR_SETUP_HIGH_LIMIT : XTR_SETUP_VALUE};
    }
    const uint16_t before = word(m, MODULE_CHOICE), count = word(m, MODULE_COUNT);
    int32_t next = signed_word((uint16_t)(before + step));
    if (next < -1) next = -1;
    const bool above = next >= count;
    if (above) next = (int32_t)count - 1;
    write_word(m, MODULE_CHOICE, (uint16_t)next);
    uint8_t *audio = at(m, AUDIO, 1);
    *audio &= (uint8_t)~XTR_TRACKER_ENABLED;
    if (next) *audio |= XTR_TRACKER_ENABLED;
    return (XtrSetupChange){before, (uint16_t)next, above ? XTR_SETUP_HIGH_LIMIT : XTR_SETUP_VALUE};
}

static void caption(XtrMenuMemory m, uint32_t address, uint32_t source)
{
    const uint8_t *name = at(m, source, 12);
    uint8_t *out = at(m, address + 1, 13);
    memset(out, ' ', 12);
    for (unsigned i = 0; i < 12 && name[i]; ++i) out[i] = name[i];
    out[12] = 0;
}

uint32_t xtr_setup_caption(XtrMenuMemory m, XtrSetupOption option)
{
    switch (option) {
    case XTR_SETUP_LAPS:
        *at(m, LAPS_TEXT + 1, 1) = (uint8_t)(word(m, LAPS) + '0');
        return LAPS_TEXT;
    case XTR_SETUP_BANK:
        caption(m, BANK_TEXT, BANK_NAMES + 32 * (uint32_t)word(m, XTR_SETUP_SOUND_BANK));
        return BANK_TEXT;
    case XTR_SETUP_MODULE: {
        const uint16_t value = word(m, MODULE_CHOICE);
        caption(m, MODULE_TEXT, signed_word(value) < 0 ? RANDOM_MODULE :
                MODULE_NAMES + XTR_CATALOG_MODULE_BYTES * (uint32_t)value + 4);
        return MODULE_TEXT;
    }
    default: {
        const uint8_t flag = *at(m, bit_address(option), 1);
        const bool setting = option == XTR_SETUP_EFFECTS ? (flag & XTR_SFX_ENABLED) != 0 : flag != 0;
        const uint32_t base = option == XTR_SETUP_EQUAL || option == XTR_SETUP_ADAPTOR ? YES_NO : ON_OFF;
        return setting ? base : base + 5;
    }
    }
}

static void adjust_frame(XtrCallbackState *f, XtrMenuMemory m, XtrSetupOption option)
{
    const uint16_t step = word(m, 0x876a76);
    const XtrSetupChange change = xtr_setup_adjust(m, option, step);
    f->a[0] = PREFS;
    if (change.kind == XTR_SETUP_BIT) {
        f->z = !change.before;
        return;
    }
    xtr_callback_sum(f, 16, change.before, step, false);
    if (change.kind == XTR_SETUP_HIGH_LIMIT) xtr_callback_sum(f, 16, change.after + 1u, 1, true);
    xtr_callback_word(&f->d[0], step);
    xtr_callback_word(&f->d[1], change.after);
    xtr_callback_test(f, 16, change.after);
    /* Disabling the module ends in BCLR after its preceding bit set. */
    if (option == XTR_SETUP_MODULE && !change.after) f->z = 0;
}

static void caption_frame(XtrCallbackState *f, XtrMenuMemory m, XtrSetupOption option)
{
    f->a[0] = xtr_setup_caption(m, option);
    if (option == XTR_SETUP_LAPS) f->x = *at(m, f->a[0] + 1, 1) < '0';
    /* Formatted captions leave the NUL-write flags after restoring D0. */
    if (option == XTR_SETUP_BANK || option == XTR_SETUP_MODULE) xtr_callback_test(f, 8, 0);
    else xtr_callback_test(f, 32, f->d[0]);
}

bool xtr_setup_frame(XtrCallbackState *f, XtrMenuMemory m, bool always_autosave)
{
    static const struct { uint32_t change, caption; } rows[XTR_SETUP_OPTIONS] = {
        [XTR_SETUP_LAPS] = {0x86eaca, 0x86ebf6}, [XTR_SETUP_EFFECTS] = {0x86eaf6, 0x86ec14},
        [XTR_SETUP_BANK] = {0x86eb04, 0x86ec36}, [XTR_SETUP_MODULE] = {0x86eb3a, 0x86ec86},
        [XTR_SETUP_WEAPONS] = {0x86eb7c, 0x86ece0}, [XTR_SETUP_EQUAL] = {0x86eb8a, 0x86ed00},
        [XTR_SETUP_ADAPTOR] = {0x86eb98, 0x86ed22}, [XTR_SETUP_AUTOSAVE_TIMES] = {0x86eba6, 0x86ed44},
        [XTR_SETUP_AUTOSAVE_SETUP] = {0x86ebb4, 0x86ed66},
    };
    if (f->pc < rows[0].change || f->pc > rows[XTR_SETUP_OPTIONS - 1].caption) return false;
    for (unsigned i = 0; i < XTR_SETUP_OPTIONS; ++i) {
        if (f->pc == rows[i].change) {
            if (always_autosave && (i == XTR_SETUP_AUTOSAVE_TIMES || i == XTR_SETUP_AUTOSAVE_SETUP)) {
                f->a[0] = PREFS;
                f->z = false;
            } else adjust_frame(f, m, (XtrSetupOption)i);
            return true;
        }
        if (f->pc == rows[i].caption) { caption_frame(f, m, (XtrSetupOption)i); return true; }
    }
    return false;
}

void xtr_setup_enable_autosave(XtrMenuMemory m)
{
    *at(m, SAVE_TIMES, 1) = 1;
    *at(m, SAVE_SETUP, 1) = 1;
}

static bool save_display(XtrMenuMemory m, XtrSetupWrite write, void *context)
{
    return !*at(m, PREFS + 0x42, 1) ||
           write(context, ".scrprefs", at(m, XTR_BOOT_DISPLAY_PREFS, 1024), 1024);
}

static bool save_laps(XtrMenuMemory m, XtrSetupWrite write, void *context)
{
    return write(context, ".laptimes", at(m, XTR_BOOT_LAP_RECORDS, 9728), 9728);
}

static bool save_preferences(XtrMenuMemory m, XtrSetupWrite write, void *context)
{
    bool ok = true;
    static const struct { const char *name; uint32_t address, size; } files[] = {
        {".controls", XTR_BOOT_INPUT_MAP, 56},
        {".preferences", XTR_BOOT_PREFERENCES, 106}, {".extendedprefs", XTR_BOOT_EXTENDED_PREFS, 106}
    };
    for (unsigned i = 0; i < sizeof(files) / sizeof(*files); ++i)
        if (!write(context, files[i].name, at(m, files[i].address, files[i].size), files[i].size))
            ok = false;
    return ok;
}

bool xtr_save_setup(XtrMenuMemory m, XtrSetupWrite write, void *context)
{
    bool ok = save_display(m, write, context);
    if (!save_laps(m, write, context)) ok = false;
    if (!save_preferences(m, write, context)) ok = false;
    return ok;
}

bool xtr_autosave_setup(XtrMenuMemory m, XtrSetupWrite write, void *context)
{
    bool ok = true;
    if (*at(m, SAVE_SETUP, 1)) {
        ok = save_display(m, write, context);
        if (!save_preferences(m, write, context)) ok = false;
    }
    if (*at(m, SAVE_TIMES, 1) && !save_laps(m, write, context)) ok = false;
    return ok;
}
