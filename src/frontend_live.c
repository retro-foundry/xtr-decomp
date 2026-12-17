#include "frontend_live.h"
#include "course_menu.h"
#include "front_music.h"
#include "frontend_boot.h"
#include "menu_flow.h"
#include "menu_ram.h"
#include "native_menu_race.h"
#include "setup_options.h"
#include "track_picker.h"

#ifdef __amigaos__
#include "amiga_link.h"
#include <string.h>
#endif

enum {
    RESET_MENU_INPUT = 0x86c674, MENU_DISPLAY_BOUNDARY = 0x86c65a, MENU_ADJUSTMENT = 0x876a76,
    MAIN_MENU = 0x876a80, PLAYER_COUNT_MENU = 0x876ac8, SETUP_MENU = 0x876b84, MAIN_LINK_UP_ROW = 2,
    CUP_MENU = 0x876ccc, SINGLE_RACE_MENU = 0x876d8c, TITLE_EXIT = 0x8773f2,
    MENU_DISPLAY_TOKEN = 0xdff000, OPT_APPLIED = 0x86e5dc,
};

static void call(XtrFrontendLive *h, uint32_t entry)
{
    h->draw.call(h->draw.memory.context, entry);
}

static void open_menu_on_confirm(XtrFrontendLive *h, uint32_t menu)
{
    XtrCallbackState *f = h->draw.frame;
    xtr_callback_compare(f, 16, xtr_menu_read16(h->draw.memory, MENU_ADJUSTMENT), 0);
    if (f->z) {
        f->a[0] = menu;
        call(h, XTR_MENU_OPEN_ENTRY);
    }
}

static void select_player_count(XtrFrontendLive *h, uint16_t count)
{
    if (xtr_player_count_frame(h->draw.frame, h->draw.memory, count) == XTR_PLAYERS_OPEN_MODES)
        call(h, XTR_MENU_OPEN_ENTRY);
}

static void push(XtrFrontendLive *h, uint32_t continuation)
{
    h->push_packed(h->draw.memory.context, continuation);
}

static void pop(XtrFrontendLive *h, bool packed)
{
    h->draw.frame->pc = h->pop(h->draw.memory.context, packed);
}

static void require_service(XtrFrontendLive *h, XtrFrontServiceFault fault)
{
    if (fault.reason || fault.file != XTR_FILE_OK) h->service_fault(h->draw.memory.context, &fault);
}

static void require_file(XtrFrontendLive *h, XtrFileStatus status, const char *path, uint32_t address)
{
    if (status == XTR_FILE_OK) return;
    XtrFrontServiceFault fault = {.address = address, .file = status};
    size_t size = 0;
    while (path && size + 1 < sizeof fault.name && path[size]) {
        fault.name[size] = path[size];
        ++size;
    }
    h->service_fault(h->draw.memory.context, &fault);
}

static void require_art(XtrFrontendLive *h, XtrArtFault fault)
{
    if (fault.reason || fault.status != XTR_FILE_OK) h->art_fault(h->draw.memory.context, &fault);
}

static void require_text(XtrFrontendLive *h, XtrMenuTextFault fault)
{
    if (fault.reason) h->fatal(h->draw.memory.context, fault.reason, fault.address);
}

static uint16_t entropy(void *ctx)
{
    XtrFrontendLive *h = ctx;
    uint16_t word = 0;
    require_service(h, xtr_front_service_entropy(h->services, &word));
    return word;
}

static bool write_setup(void *ctx, const char *name, const uint8_t *bytes, uint32_t size)
{
    XtrFrontendLive *h = ctx;
    return xtr_front_service_write_setting(h->services, name, bytes, size);
}

static bool suppress_theme(XtrFrontendLive *h)
{
    return xtr_menu_read8(h->draw.memory, 0x876598) != 0; /* Original low-memory suppression. */
}

static void request_theme(XtrFrontendLive *h)
{
    if (!h->theme.asset) {
        static const char module[] = "Modules/Mod.Theme";
        if (!h->theme_file.size)
            require_file(h, xtr_asset_file_read(&h->services->roots, module, XTR_FILE_ASSET, &h->theme_file),
                         module, 0x86d246);
        call(h, RESET_MENU_INPUT);
        if (!xtr_menu_theme_request(&h->theme, h->theme_file.bytes, h->theme_file.size, suppress_theme(h)))
            h->fatal(h->draw.memory.context, "invalid XTR FrontEnd theme", 0x86d246);
    }
    xtr_callback_test(h->draw.frame, 32, 1);
}

static void restart_theme(XtrFrontendLive *h)
{
    if (!xtr_menu_theme_restart(&h->theme, suppress_theme(h)))
        h->fatal(h->draw.memory.context, "invalid XTR FrontEnd theme restart", 0x87452e);
}

static void open_title(XtrFrontendLive *h)
{
    xtr_frontend_art_background(h->draw.art, XTR_SCENE_TITLE);
    call(h, RESET_MENU_INPUT);
    request_theme(h);
    xtr_begin_title_screen(h->draw.memory);
}

static void credits(XtrFrontendLive *h) { require_text(h, xtr_front_menu_credits(&h->draw)); }

static void update_title(XtrFrontendLive *h)
{
    if (xtr_menu_read8(h->draw.memory, TITLE_EXIT)) xtr_finish_title_screen(h->draw.memory);
    else {
        credits(h);
        xtr_menu_fire_frame(h->draw.frame, h->draw.memory, XTR_MENU_TITLE_FIRE);
    }
}

static void open_main_menu(XtrFrontendLive *h)
{
    xtr_frontend_art_background(h->draw.art, XTR_SCENE_MENU);
    call(h, RESET_MENU_INPUT);
    request_theme(h);
    restart_theme(h);
    h->draw.frame->a[0] = MAIN_MENU;
    call(h, XTR_MENU_OPEN_ENTRY);
    xtr_reset_menu_key_sequences(h->draw.memory);
    xtr_callback_test(h->draw.frame, 8, 0);
    xtr_main_menu_ready(h->draw.memory);
}

static void dispatch_input(XtrFrontendLive *h)
{
    static const uint32_t handlers[] = {0, XTR_MENU_UP_ENTRY, XTR_MENU_DOWN_ENTRY, 0x86e586, 0x86e57c, 0x86e590};
    static const uint32_t returns[] = {0, 0x86e344, 0x86e35a, 0x86e370, 0x86e386, 0x86e3aa};
    const XtrMenuInput action = xtr_menu_input_frame(h->draw.frame, h->draw.memory);
    if (action == XTR_MENU_IDLE) pop(h, true);
    else {
        push(h, returns[action]);
        h->draw.frame->pc = handlers[action];
    }
}

static void activate_option(XtrFrontendLive *h, uint32_t entry)
{
    XtrCallbackState *f = h->draw.frame;
    const bool adjustable = entry != 0x86e598;
    const uint16_t direction = entry == 0x86e586 ? 0xffffu : entry == 0x86e57c ? 1u : 0u;
    if (adjustable) xtr_callback_test(f, 16, direction);
    const XtrMenuOption option = xtr_menu_option(h->draw.memory, adjustable, direction);
    xtr_callback_word(&f->d[0], option.selected);
    f->a[0] = option.callback;
    if (option.menu == MAIN_MENU && !option.adjustment &&
        !xtr_frontend_art_buttons(h->draw.art, option.selected, 2))
        h->fatal(h->draw.memory.context, "unsupported selected FrontEnd button", option.menu);
    f->d[0] = option.callback;
    xtr_callback_test(f, 32, option.callback);
    if (option.callback) {
        push(h, OPT_APPLIED);
        f->pc = option.callback;
    } else pop(h, true);
}

void xtr_frontend_live_redraw(XtrFrontendLive *h)
{
    const XtrFrontMenuFault fault = xtr_front_menu_rows(&h->draw);
    require_text(h, fault.text);
    require_art(h, fault.art);
#ifdef __amigaos__
    const uint32_t menu = xtr_menu_read32(h->draw.memory, 0x876a72);
    if (h->link_notice && (menu == 0x876b10 || (menu == MAIN_MENU && !strcmp(h->link_notice, "LINK FAILED")))) {
        const char *message = h->link_notice;
        unsigned col = (32 - strlen(message)) / 2;
        for (unsigned i = 0; message[i]; ++i)
            xtr_frontend_art_glyph(h->draw.art, message[i], col + i, 17, 4);
    }
#endif
}

static void modal_call(void *ctx, uint32_t entry) { call(ctx, entry); }

static void modal_text(void *ctx, XtrPreviewLine line)
{
    XtrFrontendLive *h = ctx;
    require_text(h, xtr_front_menu_line(&h->draw, line));
}

static bool modal_glyph(void *ctx, unsigned ch, unsigned col, unsigned row, unsigned style)
{
    XtrFrontendLive *h = ctx;
    return xtr_frontend_art_glyph(h->draw.art, ch, col, row, style);
}

static void course_background(void *ctx, bool picker)
{
    XtrFrontendLive *h = ctx;
    xtr_frontend_art_background(h->draw.art, picker ? XTR_SCENE_PICKER : XTR_SCENE_PREVIEW);
}

static bool course_preview(void *ctx, bool layout, uint32_t filename)
{
    XtrFrontendLive *h = ctx;
    char name[XTR_FRONT_ASSET_NAME] = {0};
    if (filename) {
        const char *error = xtr_front_asset_name(h->services->memory.data, filename, true, name);
        if (error) h->fatal(h->draw.memory.context, error, filename);
    }
    bool ready = false;
    require_art(h, xtr_frontend_art_preview(h->draw.art, name, layout, &ready));
    return ready;
}

static void panel_art(void *ctx, XtrMenuPanelArt art, unsigned variant)
{
    XtrFrontendLive *h = ctx;
    require_art(h, xtr_frontend_art_panel(h->draw.art, art, variant));
}

static void save_lap_times(void *ctx)
{
    XtrFrontendLive *h = ctx;
    xtr_front_service_save_lap_times(h->services);
}

static void race_module(XtrFrontendLive *h, bool release)
{
    const XtrFrontMusicHost host = {
        h->services->roots, h->storage, &h->services->heap, &h->services->calls, h, modal_call,
    };
    const XtrFrontMusicFault fault = release ? xtr_front_music_release(h->draw.frame, &host) :
                                              xtr_front_music_load(h->draw.frame, &host);
    require_service(h, xtr_front_service_heap_fault(fault.heap, fault.address));
    if (fault.reason) h->fatal(h->draw.memory.context, fault.reason, fault.address);
    require_file(h, fault.file, fault.path, fault.address);
}

static void load_race_module(void *ctx) { race_module(ctx, false); }

static uint8_t *modal_span(void *ctx, uint32_t address, uint32_t bytes)
{
    XtrFrontendLive *h = ctx;
    const XtrMenuMemory m = h->draw.memory;
    return m.span(m.context, address, bytes);
}

static XtrNativeMenuRace menu_race(XtrFrontendLive *h)
{
    return (XtrNativeMenuRace){{h, modal_span}, h->draw.frame, modal_call, load_race_module};
}

void xtr_frontend_live_load_race_sound(XtrFrontendLive *h)
{
    const XtrNativeMenuRace host = menu_race(h);
    xtr_native_menu_race_load_sound(&host);
}

void xtr_frontend_live_bind(XtrFrontendLive *h)
{
    h->panels = (XtrMenuPanels){.result_page = XTR_POST_UNSUPPORTED};
}

void xtr_frontend_live_close(XtrFrontendLive *h)
{
#ifdef __amigaos__
    xtr_amiga_link_close();
#endif
    xtr_menu_theme_release(&h->theme);
    xtr_asset_file_destroy(&h->theme_file);
}

bool xtr_frontend_live_shutdown(XtrFrontendLive *h)
{
    if (h->saved) return false;
    h->saved = true;
    XtrMenuMemory m = h->draw.memory;
    if (h->draw.editor->binding)
        xtr_editor_cancel(h->draw.editor, m.span(m.context, XTR_BOOT_INPUT_MAP, XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS));
    // The web frontend has already saved changes as they were committed.
    if (!h->always_autosave) xtr_autosave_setup(h->draw.memory, write_setup, h);
    xtr_menu_theme_release(&h->theme);
    return true;
}

static bool allocate_display(void *ctx)
{
    XtrFrontendLive *h = ctx;
    const XtrNativeMenuRace host = menu_race(h);
    return xtr_native_menu_race_service(&host, XTR_MENU_ALLOCATE_DISPLAY);
}

static bool read_setting(void *ctx, const char *name, uint8_t *bytes, uint32_t size)
{
    XtrFrontendLive *h = ctx;
    const XtrFileStatus status = xtr_front_service_read_setting(h->services, name, bytes, size);
    if (status == XTR_FILE_ABSENT) return false;
    require_file(h, status, name, 0x86db38);
    return true;
}

void xtr_frontend_live_boot(XtrFrontendLive *h)
{
    const XtrFrontendBoot host = {{h, modal_span}, h->services->roots, read_setting,
                                  entropy, allocate_display, modal_call};
    const XtrBootFault fault = xtr_frontend_boot(h->draw.frame, &host);
    if (fault.reason) h->fatal(h->draw.memory.context, fault.reason, fault.address);
    require_file(h, fault.file, fault.path, fault.address);
#ifdef __amigaos__
    xtr_menu_write8(h->draw.memory, 0x876f06, 1);
    if (xtr_menu_read16(h->draw.memory, XTR_DRIVER_SETTINGS + 0x4c) > 5)
        xtr_menu_write16(h->draw.memory, XTR_DRIVER_SETTINGS + 0x4c, 2);
#else
    xtr_hide_menu_option(h->draw.memory, MAIN_MENU, MAIN_LINK_UP_ROW);
    xtr_frontend_art_hide_button(h->draw.art, MAIN_LINK_UP_ROW);
#endif
}

void xtr_frontend_live_compose(XtrFrontendLive *h, uint32_t screen[XTR_MENU_PIXELS])
{
    XtrDriverGrid grid = {0};
    if (xtr_frontend_art_scene(h->draw.art) == XTR_SCENE_DRIVER) {
        const XtrMenuMemory m = h->draw.memory;
        const uint16_t first = xtr_menu_read16(m, 0x877aea);
        grid.count = xtr_menu_read16(m, 0x877aec);
        if (grid.count > XTR_DRIVER_PADS || first + grid.count > XTR_DRIVER_COUNT)
            h->fatal(h->draw.memory.context, "invalid original driver selection table", 0x877aea);
        for (unsigned i = 0; i < XTR_DRIVER_PADS && i < grid.count; ++i) {
            const uint32_t address = 0x877af4 + 2 * (first + i);
            const unsigned driver = xtr_menu_read16(m, address);
            if (driver >= XTR_DRIVER_COUNT) h->fatal(h->draw.memory.context, "invalid original driver index", address);
            grid.players[i].driver = driver;
            grid.players[i].confirmed = xtr_menu_read8(m, 0x877b0c + first + i) != 0;
        }
    }
    xtr_frontend_art_compose(h->draw.art, screen, &grid);
}


#ifdef __amigaos__
static void link_disconnected(XtrFrontendLive *h)
{
    XtrMenuMemory m = h->draw.memory;
    xtr_amiga_link_close();
    xtr_menu_write8(m, XTR_DRIVER_LINK_ROLE, 0);
    xtr_menu_write8(m, XTR_DRIVER_LINK_ROLE + 1, 0);
    xtr_menu_write8(m, XTR_DRIVER_LINK, 0);
    xtr_menu_write8(m, 0x876f06, 1);
}

static void link_failed(XtrFrontendLive *h)
{
    link_disconnected(h);
    xtr_menu_write8(h->draw.memory, XTR_DRIVER_LINK_FAILED, 0xff);
    h->link_notice = "LINK FAILED";
}

static void link_result(XtrFrontendLive *h, bool ok)
{
    if (!ok) link_failed(h);
    h->draw.frame->d[0] = ok ? 0 : UINT32_MAX;
    xtr_callback_test(h->draw.frame, 16, h->draw.frame->d[0]);
}

static void link_connect(XtrFrontendLive *h, unsigned role, unsigned mode)
{
    XtrMenuMemory m = h->draw.memory;
    link_disconnected(h);
    const bool ok = xtr_amiga_link_connect(xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0x4c), role, mode, h->dial_number);
    if (ok) {
        xtr_menu_write8(m, XTR_DRIVER_LINK_ROLE, role);
        xtr_menu_write8(m, XTR_DRIVER_LINK_ROLE + 1, mode);
        xtr_menu_write8(m, XTR_DRIVER_LINK, 0xff);
        xtr_menu_write8(m, 0x876f06, 0);
    }
    h->link_notice = ok ? "CONNECTED" : "FAILED TO CONNECT";
    xtr_frontend_art_clear_text(h->draw.art);
    xtr_frontend_live_redraw(h);
}

static void dial_prompt(XtrFrontendLive *h)
{
    xtr_frontend_art_clear_text(h->draw.art);
    const char *lines[] = {"ENTER TELEPHONE NUMBER", h->dial_number, "RETURN TO DIAL, ESC TO CANCEL"};
    for (unsigned row = 0; row < 3; ++row) {
        unsigned col = (32 - strlen(lines[row])) / 2;
        for (unsigned i = 0; lines[row][i]; ++i)
            xtr_frontend_art_glyph(h->draw.art, lines[row][i], col + i, 9 + row * 2, 4);
    }
}

static bool link_menu_step(XtrFrontendLive *h, uint32_t entry)
{
    XtrCallbackState *f = h->draw.frame;
    XtrMenuMemory m = h->draw.memory;
    const int16_t adjustment = (int16_t)xtr_menu_read16(m, MENU_ADJUSTMENT);
    switch (entry) {
    case 0x86e62a:
        h->link_notice = xtr_menu_read8(m, XTR_DRIVER_LINK) ? "CONNECTED" : NULL;
        open_menu_on_confirm(h, 0x876b10);
        break;
    case 0x86e798: case 0x86e80e: case 0x86e90a:
        if (adjustment) break;
        h->link_notice = "ATTEMPTING CONNECTION";
        xtr_frontend_art_clear_text(h->draw.art);
        xtr_frontend_live_redraw(h);
        f->pc = entry + 12;
        return true;
    case 0x86e7a4: case 0x86e81a: case 0x86e916:
        link_connect(h, entry != 0x86e7a4, entry == 0x86e916 ? 2 : 0);
        break;
    case 0x86e884:
        if (adjustment) break;
        memset(h->dial_number, 0, sizeof h->dial_number);
        dial_prompt(h);
        f->pc = 0x86e890;
        return true;
    case 0x86e890: {
        const unsigned key = h->input->pressed_key;
        const unsigned size = strlen(h->dial_number);
        if (key == 0x45) {
            xtr_frontend_art_clear_text(h->draw.art);
            break;
        }
        if (key == 0x44 && size) {
            h->link_notice = "ATTEMPTING CONNECTION";
            xtr_frontend_art_clear_text(h->draw.art);
            xtr_frontend_live_redraw(h);
            f->pc = 0x86e8a0;
            return true;
        }
        if (key >= 1 && key <= 10 && size < sizeof h->dial_number - 1)
            h->dial_number[size] = key == 10 ? '0' : '0' + key;
        else if (key == 0x41 && size) h->dial_number[size - 1] = 0;
        dial_prompt(h);
        return true;
    }
    case 0x86e8a0: link_connect(h, 0, 1); break;
    case 0x86e980: {
        int baud = (int)xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0x4c) + adjustment;
        if (baud < 0) baud = 0;
        if (baud > 5) baud = 5;
        if (!xtr_menu_read8(m, XTR_DRIVER_LINK))
            xtr_menu_write16(m, XTR_DRIVER_SETTINGS + 0x4c, baud);
        break;
    }
    case 0x86ea18:
        f->a[0] = 0x876f15 + 7u * xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0x4c);
        break;
    case 0x86e9b0: case 0x876142:
        if (entry == 0x876142 || !adjustment) {
            link_disconnected(h);
            h->link_notice = NULL;
            xtr_frontend_art_clear_text(h->draw.art);
        }
        break;
    case 0x86ea00: open_menu_on_confirm(h, MAIN_MENU); break;
    case 0x873fc6:
        if (!xtr_amiga_link_settings(m)) {
            link_failed(h);
            break;
        }
        if (xtr_menu_read8(m, XTR_DRIVER_LINK_ROLE)) xtr_seed_course_picker(m);
        f->pc = XTR_COMPETITION_BEGIN_SCRIPT;
        return true;
    case 0x87403e:
        if (!xtr_menu_read8(m, XTR_DRIVER_LINK_ROLE)) {
            f->pc = XTR_COMPETITION_COURSE_PICKER;
            return true;
        }
        call(h, 0x86e142);
        f->a[1] = xtr_competition_advance(m);
        f->a[0] = xtr_menu_read32(m, f->a[7]);
        f->a[7] += 4;
        break;
    case 0x86e12c: {
        uint8_t empty[32] = {0};
        uint32_t course = xtr_menu_read32(m, XTR_PREVIEW_COURSE);
        link_result(h, xtr_amiga_link_send(course ? m.span(m.context, course, 32) : empty, 32));
        break;
    }
    case 0x86e142: {
        uint8_t name[32];
        bool ok = xtr_amiga_link_receive(name, sizeof name);
        if (ok && name[0] && memchr(name, 0, sizeof name)) {
            const uint32_t course = xtr_menu_read32(m, 0x878552);
            memcpy(m.span(m.context, course, 32), name, 32);
            xtr_menu_write32(m, XTR_PREVIEW_COURSE, course);
        } else if (ok && !name[0]) xtr_menu_write8(m, XTR_DRIVER_LINK_FAILED, 0xff);
        else ok = false;
        link_result(h, ok);
        break;
    }
    case 0x86e082: case 0x86e0aa: {
        uint8_t data[24];
        const unsigned home = xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0xa);
        const unsigned away = xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0xc);
        /* The original protocol transmits only four selected driver words.
         * Two RTG peers also exchange the remaining slots for larger games. */
        const unsigned selections = home + away > 4 ? 16 : 8;
        bool ok;
        if (entry == 0x86e082) {
            memcpy(data, m.span(m.context, XTR_DRIVER_TAKEN, 8), 8);
            memcpy(data + 8, m.span(m.context, XTR_DRIVER_SELECTED, selections), selections);
            ok = xtr_amiga_link_send(data, 8 + selections);
        } else {
            ok = xtr_amiga_link_receive(data, 8 + selections);
            if (ok) {
                memcpy(m.span(m.context, XTR_DRIVER_TAKEN, 8), data, 8);
                memcpy(m.span(m.context, XTR_DRIVER_SELECTED, selections), data + 8, selections);
                if (xtr_menu_read8(m, XTR_DRIVER_LINK_ROLE)) {
                    unsigned driver = 0;
                    for (unsigned i = home; i < home + away; ++i) {
                        while (driver < 8 && data[driver]) ++driver;
                        if (driver >= 8) { ok = false; break; }
                        xtr_menu_write16(m, XTR_DRIVER_SELECTED + 2 * i, driver++);
                    }
                }
            }
        }
        link_result(h, ok);
        break;
    }
    case 0x86d6fe: case 0x86d8c4: /* The bundled CD assets are locally available. */
        break;
    default: return false;
    }
    pop(h, true);
    return true;
}
#endif

bool xtr_frontend_live_step(XtrFrontendLive *h)
{
    XtrCallbackState *f = h->draw.frame;
    const XtrMenuMemory m = h->draw.memory;
    XtrFrontendArt *art = h->draw.art;
    const uint32_t entry = f->pc;
#ifdef __amigaos__
    if (link_menu_step(h, entry)) return true;
#endif
    switch (entry) {
    case 0x86e272: open_main_menu(h); break;
    case 0x86f5b2: open_title(h); break;
    case 0x86f674: update_title(h); break;
    case XTR_MENU_DISPATCH_ENTRY: case XTR_MENU_AFTER_CALLBACK: case XTR_MENU_FINISH_PASS:
        xtr_dispatch_menu(f, m);
        return true;
    case 0x86e2de: /* Finish the active menu pass without a physical display reset. */
        xtr_menu_write32(m, 0x876418, 0xa918);
        xtr_menu_write32(m, 0x87645a, 0);
        xtr_menu_write8(m, 0x8768c7, 0xff);
        xtr_callback_test(f, 32, 0);
        pop(h, true);
        return true;
    case 0x86e30e: {
        const uint8_t leave = xtr_menu_read8(m, 0x876a7a);
        xtr_callback_test(f, 8, leave);
        if (leave) {
            f->pc = 0x86e2de;
        } else {
            push(h, 0x86e318);
            f->pc = XTR_MENU_INPUT_ENTRY;
        }
        return true;
    }
    case 0x86e318:
        push(h, 0x86e31c);
        f->pc = 0x86f30c;
        return true;
    case 0x86f30c: {
        const uint8_t raw = h->input->pressed_key ? h->input->pressed_key : xtr_menu_read8(m, 0x8768d0);
        h->input->pressed_key = 0;
        f->d[0] = (f->d[0] & 0xffffff00u) | raw;
        xtr_callback_compare(f, 8, raw, 0xff);
        xtr_process_menu_raw_key(m, raw);
        break;
    }
    case XTR_MENU_INPUT_ENTRY: dispatch_input(h); return true;
    case 0x86e344: case 0x86e35a: case 0x86e370: case 0x86e386: case 0x86e3aa:
        xtr_menu_start_input_cooldown(m);
        xtr_callback_test(f, 16, 10);
        /* fall through */
    case 0x86e31c:
        pop(h, true);
        return true;
    case XTR_MENU_OPEN_ENTRY: case XTR_MENU_UP_ENTRY: case XTR_MENU_DOWN_ENTRY: {
        const bool open = entry == XTR_MENU_OPEN_ENTRY;
        if (!xtr_menu_cursor_frame(f, m, open, entry == XTR_MENU_DOWN_ENTRY))
            h->fatal(h->draw.memory.context, "invalid FrontEnd menu cursor", f->a[0]);
        if (open) {
            xtr_frontend_art_clear_text(art);
            xtr_callback_test(f, 32, 0);
        }
        f->pc = XTR_MENU_DRAW_ENTRY;
        return true;
    }
    case 0x86e57c: case 0x86e586: case 0x86e590: case 0x86e598:
        activate_option(h, entry);
        return true;
    case OPT_APPLIED:
        f->pc = XTR_MENU_DRAW_ENTRY;
        return true;
    case 0x86e612:
        if (h->input->connected_ports == XTR_PAD_ALL_PORTS) {
            select_player_count(h, XTR_CONTROL_SLOTS);
            break;
        }
        /* Fall through. Game Type's Exit always lets players change the count. */
    case 0x86ee34: open_menu_on_confirm(h, PLAYER_COUNT_MENU); break;
    case 0x86e642: open_menu_on_confirm(h, SETUP_MENU); break;
    case 0x86e73e: case 0x86ebde: open_menu_on_confirm(h, MAIN_MENU); break;
    case 0x86ebc2:
        xtr_callback_compare(f, 16, xtr_menu_read16(m, MENU_ADJUSTMENT), 0);
        if (f->z) {
            call(h, 0x86d96a);
            f->a[0] = SETUP_MENU;
            call(h, XTR_MENU_OPEN_ENTRY);
        }
        break;
    case 0x86e65a:
        xtr_callback_compare(f, 16, xtr_menu_read16(m, MENU_ADJUSTMENT), 0);
        if (f->z) {
            xtr_music_stop(&h->theme.player);
            call(h, 0x86d15e);
            restart_theme(h);
        }
        break;
    case 0x86e67a:
        xtr_callback_compare(f, 16, xtr_menu_read16(m, MENU_ADJUSTMENT), 0);
        if (f->z) xtr_menu_write8(m, 0x8768c6, 0xff);
        break;
    case XTR_CONTROLS_OPEN: case XTR_CONTROLS_PLAYER: case XTR_CONTROLS_DEVICE: case XTR_CONTROLS_TYPE:
    case XTR_CONTROLS_THROTTLE: case XTR_CONTROLS_STEER: case XTR_CONTROLS_BIND: case XTR_CONTROLS_EXIT:
    case XTR_CONTROLS_CAPTION_PLAYER: case XTR_CONTROLS_CAPTION_DEVICE: case XTR_CONTROLS_CAPTION_TYPE:
    case XTR_CONTROLS_CAPTION_THROTTLE: case XTR_CONTROLS_CAPTION_STEER: {
        xtr_front_menu_controls(&h->draw, entry);
        break;
    }
    case XTR_MENU_DRAW_ENTRY: xtr_frontend_live_redraw(h); break;
    case XTR_MENU_MEASURE_ENTRY:
        if (!xtr_menu_measure_frame(f, m)) h->fatal(h->draw.memory.context, "unterminated FrontEnd text", f->a[0]);
        break;
    case XTR_MENU_CENTER_ENTRY: xtr_menu_center_frame(f, m); break;
    case XTR_MENU_PRINT_ENTRY: {
        require_text(h, xtr_front_menu_text(&h->draw));
        break;
    }
    case XTR_MENU_FONT_ENTRY:
        xtr_callback_test(f, 32, xtr_menu_select_font(m, (uint16_t)(f->d[2])));
        break;
    case XTR_MENU_CREDITS_ENTRY: credits(h); break;
    case 0x86f5a2: {
        const uint32_t title_timer = 0x8773ee;
        const uint16_t counter = xtr_menu_read16(m, title_timer);
        if (counter) xtr_menu_write16(m, title_timer, (uint16_t)xtr_callback_sum(f, 16, counter, 1, true));
        else xtr_callback_test(f, 16, 0);
        pop(h, true);
        return true;
    }
    case XTR_TITLE_FIRE_ENTRY: case XTR_RESULTS_FIRE_ENTRY: case XTR_AWARD_FIRE_ENTRY:
        xtr_menu_fire_frame(f, m, f->pc == XTR_TITLE_FIRE_ENTRY ? XTR_MENU_TITLE_FIRE :
            f->pc == XTR_AWARD_FIRE_ENTRY ? XTR_MENU_AWARD_FIRE : XTR_MENU_RESULTS_FIRE);
        pop(h, true);
        return true;
    case XTR_COMPETITION_OPEN: case XTR_COMPETITION_AFTER_MUSIC: case XTR_COMPETITION_OPENED:
    case XTR_COMPETITION_CLOSE: case XTR_COMPETITION_STEP: case XTR_COMPETITION_STEP_RETURN:
    case XTR_COMPETITION_GRID_RETURN: case XTR_COMPETITION_BEGIN_SCRIPT: case XTR_COMPETITION_DRIVERS:
    case XTR_COMPETITION_OPEN_SCRIPT: case XTR_COMPETITION_SELECT_COURSE:
    case XTR_COMPETITION_COURSE_PICKER: case XTR_COMPETITION_PREVIEW: case XTR_COMPETITION_ADVANCE:
        if (!xtr_menu_competition_frame(f, m))
            h->fatal(h->draw.memory.context, "invalid competition sequence", f->pc);
        return true;
    case XTR_DRIVER_OPEN_ENTRY:
        call(h, MENU_DISPLAY_BOUNDARY);
        xtr_frontend_art_background(art, XTR_SCENE_DRIVER);
        call(h, RESET_MENU_INPUT);
        if (!xtr_driver_setup(m))
            h->fatal(h->draw.memory.context, "invalid original driver setup", XTR_DRIVER_LOCAL_COUNT);
        xtr_callback_test(f, 32, 0xd66c);
        pop(h, true);
        return true;
    case XTR_DRIVER_LEAVE_ENTRY:
        xtr_leave_driver_menu(m);
        xtr_callback_test(f, 32, 0);
        call(h, MENU_DISPLAY_BOUNDARY);
        call(h, RESET_MENU_INPUT);
        pop(h, true);
        return true;
    case XTR_DRIVER_POLL_ENTRY:
        if (!xtr_driver_input_frame(f, m))
            h->fatal(h->draw.memory.context, "invalid original driver selection", XTR_DRIVER_SELECTED);
        break;
    case XTR_DRIVER_COMPUTER_ENTRY:
        xtr_finish_computer_driver_list(f, xtr_fill_computer_drivers(m));
        break;
    case XTR_DRIVER_MODAL_ENTRY:
    case 0x8701de: case 0x8701f0: case 0x870202: case 0x870212: case 0x870218:
    case 0x87022a: case 0x870230: case 0x870232: case 0x870244: case 0x87024a: case 0x87025e:
        if (!xtr_driver_menu_frame(f, m))
            h->fatal(h->draw.memory.context, "invalid original driver selection", XTR_DRIVER_SELECTED);
        return true;
    case XTR_COURSE_PREVIEW_BEGIN: case XTR_COURSE_PREVIEW_WAIT:
    case 0x870932: case 0x870a2a: case 0x870a6e: case 0x871216:
    case 0x870ee6: case 0x871018: case 0x87109e: case 0x8710ae: case 0x87118c: {
        const XtrCourseMenuHost host = {m, h, modal_call, course_background, course_preview, modal_text, modal_glyph};
        const XtrCourseMenuFault fault = xtr_course_menu_step(f, &host, h->awaiting_confirm_release);
        if (fault.reason) h->fatal(h->draw.memory.context, fault.reason, fault.address);
        return true;
    }
    case 0x8861f8: case 0x886402: case 0x87309a: case 0x873042:
    case 0x87394a: case 0x873a2a: case 0x873a50: case 0x873a98: case 0x873a9c: case 0x873ab8:
    case 0x873ad2: case 0x873ad6: case 0x873ae8: case 0x873b28: case 0x873b4a:
    case 0x885f62: case 0x873f54: case 0x873f92: case 0x873f70: case 0x873f96: case 0x873f7c: case 0x873fa2:
    case 0x873984: case 0x8862fa:
    case 0x873d1c: case 0x873d38: case 0x873d66: case 0x873d90: case 0x873d94: case 0x873da8:
    case 0x873dba: case 0x873dde: case 0x873e2c: case 0x873e56: case 0x873e84: case 0x873e88:
    case 0x873e8c: case 0x873e8e: case 0x873ea2: case 0x873ed0: case 0x873ede: case 0x873eea: {
        const XtrCompetitionFault fault = xtr_run_competition(f, m, h->trace, h->awaiting_confirm_release);
        if (fault.reason) h->fatal(h->draw.memory.context, fault.reason, fault.address);
        return true;
    }
    case 0x86e68e: case 0x86e6a4: case 0x86e6b8: case 0x86e6cc: {
        const uint16_t players = f->pc == 0x86e68e ? 1 : f->pc == 0x86e6a4 ? 2 : f->pc == 0x86e6b8 ? 3 : 4;
        select_player_count(h, players);
        break;
    }
    case 0x86edcc: case 0x86ee12: {
        const uint16_t adjustment = xtr_menu_read16(m, MENU_ADJUSTMENT);
        xtr_callback_compare(f, 16, adjustment, 0);
        if (adjustment) break;
        const bool arena = entry == 0x86ee12;
        if (!arena) {
            uint16_t slots;
            const uint16_t count = xtr_limit_single_opponents(m, &slots);
            f->d[0] = (f->d[0] & 0xffff0000u) | count;
            f->d[1] = (f->d[1] & 0xffff0000u) | slots;
            f->x = xtr_menu_read16(m, XTR_BOOT_PREFERENCES + 0xc) >
                     (uint16_t)(XTR_DRIVER_COUNT - xtr_menu_read16(m, XTR_BOOT_PREFERENCES + 0xa));
        }
        f->a[0] = arena ? XTR_ARENA_MENU : SINGLE_RACE_MENU;
        call(h, XTR_MENU_OPEN_ENTRY);
        f->a[0] = XTR_BOOT_PREFERENCES;
        xtr_menu_write16(m, XTR_BOOT_PREFERENCES, arena ? 4 : 3);
        xtr_callback_test(f, 16, arena ? 4 : 3);
        break;
    }
    case 0x86ed88: case 0x86edaa: {
        const uint16_t mode = entry == 0x86ed88 ? 1 : 2;
        xtr_callback_compare(f, 16, xtr_menu_read16(m, XTR_MENU_OPTION_STEP), 0);
        const uint32_t catalogue = xtr_competition_catalogue(m, mode);
        if (catalogue) {
            f->a[0] = catalogue;
            call(h, XTR_MENU_OPEN_ENTRY);
            xtr_commit_competition_mode(m, mode);
            f->a[0] = XTR_DRIVER_SETTINGS;
            xtr_callback_test(f, 16, mode);
        }
        break;
    }
    case 0x86f022:
        if (xtr_begin_arena_selection(m)) {
            f->a[0] = XTR_BOOT_PREFERENCES;
            xtr_callback_test(f, 16, 3);
        } else xtr_callback_compare(f, 16, xtr_menu_read16(m, XTR_MENU_OPTION_STEP), 0);
        break;
    case 0x86ef70: {
        // The Amiga jumps to Game Type here. The port backs up one level
        // instead, retaining the selected cup or the Single Race options.
        const uint16_t mode = xtr_menu_read16(m, XTR_DRIVER_SETTINGS);
        open_menu_on_confirm(h, mode == 1 ? CUP_MENU : mode == 3 ? SINGLE_RACE_MENU : XTR_RACE_MODE_MENU);
        break;
    }
    case 0x86ee4c: case 0x86eea4: case 0x86eef8: case 0x86ef20: case 0x86ef48:
    case 0x86ef88: case 0x86ee8c: case 0x86eee0: case 0x86eff0: {
        const XtrCompetitionOption option = entry == 0x86ee4c ? XTR_PICK_SEASON : entry == 0x86eea4 ? XTR_PICK_CUP :
                            entry == 0x86eef8 ? XTR_PICK_THREE_WHEELER :
                            entry == 0x86ef20 ? XTR_PICK_FUEL_INJECTION :
                            entry == 0x86ef48 ? XTR_PICK_TURBO_NUTTER :
                            entry == 0x86ef88 ? XTR_PICK_SINGLE_OPPONENTS : XTR_PICK_BACK;
        if (xtr_competition_choice_frame(f, m, option)) call(h, XTR_MENU_OPEN_ENTRY);
        break;
    }
    case 0x86efb0:
        xtr_single_opponents_frame(f, m);
        break;
    case 0x86f008: {
        uint8_t digit;
        f->a[0] = xtr_single_opponents_caption(m, &digit);
        xtr_callback_test(f, 8, xtr_callback_sum(f, 8, digit, '0', false));
        break;
    }
    case 0x86f04a: {
        const XtrArenaLimitAdjustment limit = xtr_adjust_arena_limit(m);
        f->a[0] = XTR_BOOT_PREFERENCES;
        f->d[0] = (f->d[0] & 0xffff0000u) | limit.step;
        f->d[1] = (f->d[1] & 0xffff0000u) | limit.limit;
        if (limit.previous != 0x7fff) xtr_callback_sum(f, 16, limit.previous, limit.step, false);
        xtr_callback_test(f, 16, limit.changed ? limit.limit : limit.step);
        break;
    }
    case 0x86f086:
        xtr_callback_compare(f, 16, xtr_menu_read16(m, XTR_MENU_OPTION_STEP), 0);
        if (f->z) {
            f->a[0] = XTR_RACE_MODE_MENU;
            call(h, XTR_MENU_OPEN_ENTRY);
        }
        break;
    case 0x86f09e: {
        f->a[0] = xtr_arena_limit_caption(m);
        const bool infinite = xtr_menu_read16(m, XTR_ARENA_LIMIT) == 0x7fff;
        if (!infinite) f->x = false;
        xtr_callback_test(f, 8, xtr_menu_read8(m, f->a[0] + (infinite ? 8 : 2)));
        break;
    }
    case 0x8739de: case 0x873a04:
        xtr_seed_course_picker(m);
        xtr_callback_test(f, 32, xtr_menu_read32(m, 0x878556));
        break;
    case XTR_DRIVER_START_GRID_ENTRY:
        if (!xtr_start_driver_grid(f, m))
            h->fatal(h->draw.memory.context, "invalid XTR race roster selection", XTR_DRIVER_SELECTED);
        return true;
    case XTR_DRIVER_START_GRID_RETURN: pop(h, true); return true;
    case 0x8729b2: case 0x8730ea: case 0x873284:
    case 0x8734e0: case 0x8736e2: case 0x873b4c: case 0x873c08: case 0x873c68: case 0x873ce0:
    case 0x87156a: case 0x87156e: case 0x871462: case 0x871526: case 0x87157e: case 0x8716ca:
    case 0x8719c4: case 0x871a02: case 0x871a40: case 0x871a7e: case 0x871ac0: case 0x871b08: {
        const XtrMenuPanelHost host = {m, h, modal_call, panel_art, modal_text, modal_glyph, save_lap_times};
        const XtrMenuPanelFault fault = xtr_menu_panel_step(&h->panels, f, &host);
        if (fault.reason) h->fatal(h->draw.memory.context, fault.reason, fault.address);
        return true;
    }
    case XTR_MENU_RACE_PREPARE: case XTR_MENU_RACE_START: case XTR_MENU_RACE_RESUME:
    case XTR_MENU_RACE_ERROR_RETURN: case XTR_MENU_RACE_ERROR_SHOW: case XTR_MENU_RACE_ERROR_WAIT:
    case XTR_MENU_RACE_CLEAR_KEYS: {
        const XtrNativeMenuRace host = menu_race(h);
        return xtr_native_menu_race_step(&host);
    }
    case 0x86d278: {
        const XtrFrontendRandom seed = xtr_reseed_preferences(m, entropy, h);
        f->x = seed.carry;
        xtr_callback_test(f, 16, seed.value);
        break;
    }
    case 0x87bfaa: {
        const uint16_t limit = (uint16_t)(f->d[0]);
        if (!limit) h->fatal(h->draw.memory.context, "invalid zero bound for XTR FrontEnd random word", f->pc);
        const XtrFrontendRandom draw = xtr_frontend_random(m, entropy(h), limit);
        f->d[0] = (f->d[0] & 0xffff0000u) | draw.value;
        f->x = draw.carry;
        xtr_callback_test(f, 16, draw.value);
        break;
    }
    case MENU_DISPLAY_BOUNDARY: break;
    case 0x86d266:
        xtr_menu_theme_release(&h->theme);
        call(h, RESET_MENU_INPUT);
        break;
    case 0x86d96a:
#ifdef __amigaos__
        link_disconnected(h);
#endif
        xtr_default_preferences(m, entropy, h);
        if (h->always_autosave) xtr_setup_enable_autosave(m);
        f->a[0] = XTR_BOOT_PREFERENCES;
        xtr_callback_test(f, 32, 0x877f22);
        break;
    case 0x86d15e:
        xtr_save_setup(m, write_setup, h);
        call(h, RESET_MENU_INPUT);
        break;
    case XTR_FRONT_MUSIC_LOAD: race_module(h, false); break;
    case XTR_FRONT_MUSIC_RELEASE:
        race_module(h, true);
        f->a[6] = MENU_DISPLAY_TOKEN;
        break;
    case RESET_MENU_INPUT: // Leaving a modal routine resets the input buffer.
        xtr_menu_write8(m, 0x8785f1, 0);
        f->a[6] = MENU_DISPLAY_TOKEN;
        xtr_clear_menu_input(m);
        f->x = false;
        xtr_callback_test(f, 8, 0xff);
        break;
    case XTR_RACING_LIBRARY - 0x4e: {
        if (f->a[0] == XTR_BOOT_MENU_ART) xtr_frontend_art_background(art, XTR_SCENE_MENU);
        else h->fatal(h->draw.memory.context, "unknown native FrontEnd background source", f->a[0]);
        break;
    }
    case 0x87b5ce: { // Standalone glyph writes used by a few original callers.
        const uint32_t font = xtr_menu_read32(m, 0x876630);
        const uint32_t style = xtr_menu_read32(m, 0x87b5ca) - font;
        if (style % 0xa00 || !xtr_frontend_art_glyph(art, (uint8_t)(f->d[0]),
                (uint16_t)(f->d[1]), (uint16_t)(f->d[2]), style / 0xa00))
            h->fatal(h->draw.memory.context, "unsupported native FrontEnd glyph", f->pc);
        break;
    }
    case 0x87b6e2:
        xtr_frontend_art_clear_text(art);
        xtr_callback_test(f, 32, 0);
        break;
    case 0x86f118:
        if (!xtr_frontend_art_buttons(art, (uint16_t)(f->d[0]), (uint16_t)(f->d[1])))
            h->fatal(h->draw.memory.context, "unsupported native FrontEnd button", f->pc);
        break;
    case XTR_FRONT_EXEC_BASE - 0x27c: // No guest instruction cache.
    case 0x870d8c: // Track preview title frame.
        break;
    default:
        if (!xtr_setup_frame(f, m, h->always_autosave)) {
            XtrFrontServiceFault fault;
            const bool handled = xtr_front_service_call(h->services, f, &fault);
            require_service(h, fault);
            return handled;
        }
        break;
    }
    pop(h, false);
    return true;
    }
