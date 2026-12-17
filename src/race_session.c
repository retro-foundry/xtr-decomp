#include "race_session.h"
#include "race_export.h"
#include "race_hud.h"
#include "race_lifecycle.h"
#include "race_loop.h"
#include "race_ram.h"
#include "race_setup.h"
#include "race_startup.h"
#include "race_ui_step.h"

#include <string.h>
#ifdef __amigaos__
#include "amiga_link.h"
#endif

enum { DISPLAY_OWNER = 0x8dce9a, DISPLAY_TOKEN = 0xdff000 };

void xtr_race_clear_keys(XtrCallbackState *f, XtrEffectMemory m)
{
    memset(m.memory(m.context, 0x8dd8d6, 18), 0, 18);
    xtr_callback_test(f, 32, 0);
}

void xtr_race_session_defaults(XtrCallbackState *f, XtrEffectMemory m)
{
    xtr_seed_race_defaults(m);
    f->a[0] = 0x8e1dea;
    f->a[1] = 0x8e16da;
    f->d[6] = xtr_callback_sum(f, 32, 7, 1, false);
    xtr_callback_word(&f->d[7], 0xffff);
}

/* $8dda60 / $8ddb00: keep the data ownership and cleared input.
 * No host raster, interrupt, or bitplane state is handed off. */
static void handoff_display(XtrCallbackState *f, XtrEffectMemory m, bool resume)
{
    f->d[0] = 1;
    const uint16_t before = xtr_ram_read16(m, DISPLAY_OWNER);
    const uint16_t after = xtr_race_display_handoff(before, resume);
    if (resume) xtr_callback_test(f, 16, before);
    else xtr_callback_compare(f, 16, before, 1);
    if (after == before) return;
    xtr_ram_write16(m, DISPLAY_OWNER, after);
    if (resume) xtr_race_clear_keys(f, m);
    else xtr_callback_test(f, 16, 0);
}

void xtr_race_session_bind_art(XtrCallbackState *f, XtrEffectMemory m, XtrRaceMemoryQuery query, void *context)
{
    const uint32_t exec = xtr_ram_read32(m, 4);
    handoff_display(f, m, false);
    xtr_bind_race_sprite_banks(m);
    f->a[0] = 0x900f34 + 24 * 4;
    f->a[1] = 0x900f94 + 24 * 0x82;
    xtr_callback_word(&f->d[7], 0xffff);
    f->a[6] = DISPLAY_TOKEN;
    handoff_display(f, m, true);
    xtr_select_race_memory_profile(m, 0);
    handoff_display(f, m, false);
    f->d[1] = 0x20004;
    xtr_callback_test(f, 32, f->d[1]);
    f->a[6] = exec;
    query(context, f, exec - 0xd8);
    const uint32_t available = f->d[0];
    handoff_display(f, m, true);
    f->d[0] = available;
    xtr_callback_compare(f, 32, available, 0x2ee00);
    if (xtr_select_race_memory_profile(m, available)) xtr_callback_test(f, 16, 0xffff);
}

static void return_with_release_flags(XtrCallbackState *f, XtrCallbackState saved)
{
    const uint8_t flags = xtr_callback_flags(f);
    const uint32_t result = f->d[0];
    *f = saved;
    f->d[0] = result;
    xtr_callback_set_flags(f, flags);
}

XtrEffectFault xtr_race_session_status_art(XtrCallbackState *f, const XtrRaceSession *s)
{
    const XtrEffectMemory m = s->display.memory;
    const uint32_t scratch = s->display.allocate(m.context, XTR_STATUS_ART_BYTES, true);
    XtrStatusArt art;
    if (!xtr_stage_race_status_art(m, scratch, &art))
        return (XtrEffectFault){"invalid XTR status artwork roster", XTR_RACE_STATUS_ART};
    f->a[0] = art.best;
    f->a[1] = XTR_STATUS_BLANK;
    f->a[2] = art.last_source;
    f->a[3] = art.last_destination;
    f->a[4] = art.next_car;
    f->d[1] = art.last_column;
    xtr_callback_word(&f->d[5], 0xffff);
    xtr_callback_word(&f->d[6], 0xffff);
    xtr_callback_word(&f->d[7], art.blank_columns ? 0xffff : 0);
    const XtrCallbackState saved = *f;
    s->release_buffer(m.context, scratch);
    return_with_release_flags(f, saved);
    return (XtrEffectFault){0};
}

static void set_display(XtrCallbackState *f, XtrEffectMemory m, bool active)
{
    const uint32_t display = active ? xtr_ram_read32(m, 0x8e1450) : 0x11758u;
    xtr_ram_write16(m, 0x8e14a4, active);
    xtr_ram_write32(m, 0x8dce92, display);
    xtr_callback_test(f, 32, display);
}

/* $91cb78: apply the menu's course and grid before the first HUD,
 * audio setup, and published field. */
XtrEffectFault xtr_race_session_start(XtrCallbackState *f, const XtrRaceSession *s, const uint8_t *controls)
{
    XtrEffectMemory m = s->display.memory;
    xtr_race_session_defaults(f, m);
    XtrEffectFault fault = xtr_race_import_settings(f, m, controls);
    if (fault.reason) return fault;
    xtr_race_session_bind_art(f, m, s->query_fast_memory, m.context);
    m.decay_sprite_bank = xtr_ram_read32(m, 0x8e154a);
    fault = xtr_race_bind_course(f, m);
    if (fault.reason) return fault;
    fault = xtr_race_place_grid(f, m);
    if (fault.reason) return fault;
    fault = xtr_race_build_roster(f, m);
    if (fault.reason) return fault;
    fault = xtr_race_session_status_art(f, s);
    if (fault.reason) return fault;
    f->a[6] = DISPLAY_TOKEN;
    XtrDisplayConfig display = s->display;
    display.memory = m;
    fault = xtr_display_prepare(f, &display);
    if (fault.reason) return fault;
    if (!xtr_race_update_best_lap(f, m)) return (XtrEffectFault){"invalid XTR best-lap summary strip", XTR_UI_BEST_LAP};
    if (!xtr_race_update_hud(f, m)) return (XtrEffectFault){"invalid XTR race HUD roster", XTR_UI_HUD};

    f->a[6] = DISPLAY_TOKEN;
    if (xtr_ram_read16(m, 0x8e1414)) {
#ifdef __amigaos__
        if (!xtr_amiga_link_race_begin(m)) {
            xtr_ram_write16(m, xtr_ram_read32(m, 0x8e1f60) + 0x60, 1);
            return xtr_race_session_finish(f, s);
        }
#else
        return (XtrEffectFault){"original XTR serial link is not supported", 0x91c3ee};
#endif
    }
    f->a[0] = xtr_ram_read32(m, 0x8e140a);
    f->d[0] = (f->d[0] & 0xffffff00u) | xtr_ram_read8(m, 0x920300);
    f->d[1] = xtr_ram_read32(m, 0x90fa1a);
    const uint16_t sound = xtr_ram_read16(m, 0x90fa1e);
    xtr_callback_word(&f->d[2], sound);
    xtr_callback_test(f, 16, sound);
    s->start_sound(m.context);
    set_display(f, m, true);
    f->a[7] -= 4;
    xtr_ram_write32(m, f->a[7], XTR_RACE_SESSION_END);
    f->pc = XTR_RACE_RENDER_WAIT;
    return (XtrEffectFault){0};
}

static void release_draw_workspace(XtrCallbackState *f, const XtrRaceSession *s)
{
    const XtrEffectMemory m = s->display.memory;
    const XtrCallbackState saved = *f;
    const bool wide = xtr_ram_read16(m, 0x8e144c) != 0;
    uint8_t slots[XTR_RACE_RELEASE_SLOTS];
    const unsigned count = xtr_race_buffer_release_order(wide, slots);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned slot = slots[i];
        if (slot == 3 || slot == 6) {
            for (unsigned j = slot; j < slot + 3; ++j) {
                const uint32_t pointer = 0x902224 + 4 * j;
                xtr_ram_write32(m, pointer, xtr_ram_read32(m, pointer) - 16u);
            }
        }
        const uint32_t pointer = slot == XTR_RACE_DISPLAY_SCRATCH ? 0x8e1450u :
                                 slot == XTR_RACE_RASTER_SCRATCH ? 0x90224cu : 0x902224 + 4 * slot;
        s->release_buffer(m.context, xtr_ram_read32(m, pointer));
    }
    return_with_release_flags(f, saved);
    if (!wide) xtr_callback_test(f, 16, 0);
}

/* $91cbfe: publish the results while the course is still available,
 * release the chunky banks in ring order, then return to the menu. */
XtrEffectFault xtr_race_session_finish(XtrCallbackState *f, const XtrRaceSession *s)
{
    const XtrEffectMemory m = s->display.memory;
    f->a[6] = DISPLAY_TOKEN;
#ifdef __amigaos__
    if (xtr_ram_read16(m, 0x8e1414)) xtr_amiga_link_race_end(m);
#endif
    set_display(f, m, false);
    s->stop_sound(m.context);
    unsigned deferred;
    if (!xtr_publish_race_results(m, &deferred))
        return (XtrEffectFault){"invalid XTR results roster", XTR_RACE_EXPORT_RESULTS};
    s->record_export(m.context, deferred);
    release_draw_workspace(f, s);
    if (!(xtr_ram_read16(m, DISPLAY_OWNER) & 0x8000u)) {
        xtr_ram_write16(m, DISPLAY_OWNER, 1);
        xtr_race_clear_keys(f, m);
    }
    xtr_ram_write32(m, 0x8e1fa2, 0);
    f->d[0] = 1;
    f->a[6] = DISPLAY_TOKEN;
    xtr_callback_test(f, 32, 0);
    f->pc = xtr_ram_read32(m, f->a[7]);
    f->a[7] += 4;
    return (XtrEffectFault){0};
}
