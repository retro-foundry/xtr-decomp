#include "frontend_field.h"
#include "course_menu.h"
#include "frontend_startup.h"
#include "menu_flow.h"
#include "menu_panels.h"
#include "menu_ram.h"
#include "native_menu_race.h"

enum {
    MENU_DIRECTIONS_AND_FIRE = 31, FIRE = XTR_PAD_FIRE, MENU_INPUT = 0x878b32, PLAYER_INPUT = 0x878b36,
    KEY_LABELS = 0x878184, COURSE_ALTERNATE_VIEW = 1u << 5, COURSE_CANCEL = 1u << 10,
    MAX_MENU_STEPS = 500000
};

bool xtr_frontend_field_boundary(uint32_t pc, bool racing, uint32_t race_start_stop)
{
    /* These callbacks originally waited in place while VBlank updated their controls. */
#ifdef __amigaos__
    if (pc == 0x86e7a4 || pc == 0x86e81a || pc == 0x86e916 || pc == 0x86e890 || pc == 0x86e8a0) return true;
#endif
    return pc == XTR_FRONTEND_SHUTDOWN || pc == XTR_MENU_DISPATCH_ENTRY || xtr_driver_menu_yield(pc) ||
           pc == XTR_COURSE_PREVIEW_WAIT || xtr_menu_panel_waiting(pc) || pc == XTR_MENU_RACE_ERROR_WAIT ||
           (racing && pc == race_start_stop);
}

static uint8_t *controller_map(XtrMenuMemory memory)
{
    return memory.span(memory.context, XTR_BOOT_INPUT_MAP, XTR_CONTROL_BYTES * XTR_CONTROL_SLOTS);
}

static void publish_menu_controls(const XtrFrontendField *field, const XtrInputFrame *input, bool course_menu)
{
    const XtrMenuMemory m = field->memory;
    unsigned controls = input->navigation & MENU_DIRECTIONS_AND_FIRE;
    const bool cancel = course_menu && ((input->navigation & (XTR_INPUT_ESCAPE | XTR_INPUT_PAUSE)) ||
                                        (input->port[1] & XTR_PAD_EAST));
    if (!(controls & FIRE)) *field->wait_confirm_release = false;
    else if (*field->wait_confirm_release || cancel) {
        /* If the right face button cancels, don't confirm on the next screen
           while it is still held. Outside course menus it still means Fire. */
        *field->wait_confirm_release = true;
        controls &= ~FIRE;
    }
    const bool layout = course_menu && (input->navigation & XTR_INPUT_HELP);
    xtr_menu_write32(m, MENU_INPUT, controls | (cancel ? COURSE_CANCEL : 0) | (layout ? COURSE_ALTERNATE_VIEW : 0));

    uint8_t scratch[XTR_CONTROL_MAP_BYTES];
    const uint8_t *map = xtr_local_control_map(controller_map(m), field->stock_controls,
                                               input->connected_ports, scratch);
    /* The original menu only has one Fire action. Alias the four face
       buttons here, leaving the raw input intact for Change Controls. */
    XtrInputFrame menu = *input;
    for (unsigned port = 0; port < XTR_CONTROL_SLOTS; ++port)
        if (menu.port[port] & XTR_PAD_EXTRA_FACE_BUTTONS) menu.port[port] |= FIRE;
    uint32_t players = xtr_sample_frontend_players(map, &menu);
    /* Solo retains the navigation shortcuts after a remap. Multiplayer must
       not mirror a reassigned socket. */
    const bool solo = xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0xa) == 1 &&
                      xtr_menu_read16(m, XTR_DRIVER_SETTINGS + 0xc) == 0;
    if (solo || map[0] == 1) players |= controls;
    if (*field->wait_confirm_release) players &= ~FIRE;
    xtr_menu_write32(m, PLAYER_INPUT, players);
}

bool xtr_frontend_tick(const XtrFrontendField *field, const XtrInputFrame *input, bool course_menu)
{
    XtrCallbackState *frame = field->frame;
    const XtrMenuMemory m = field->memory;
    if (frame->pc == XTR_FRONTEND_SHUTDOWN) return true;
    *field->latched = *input;
    if (input->port[1] & XTR_PAD_EXTRA_FACE_BUTTONS) field->latched->navigation |= FIRE;
    input = field->latched;
    if (*field->racing) {
        uint8_t controls = (uint8_t)(input->navigation & ~(XTR_INPUT_HELP | XTR_INPUT_PAUSE));
        if (input->navigation & XTR_INPUT_PAUSE) controls |= XTR_INPUT_ESCAPE;
        field->race(m.context, controls);
        return true;
    }
    if (field->editor->binding) {
        uint8_t *map = controller_map(m);
        const uint8_t *labels = m.span(m.context, KEY_LABELS, XTR_CONTROL_KEYS);
        const bool changed = input->navigation & XTR_INPUT_ESCAPE ?
            xtr_editor_cancel(field->editor, map) : xtr_editor_bind(field->editor, map, input, labels);
        if (changed) {
            const XtrCallbackState foreground = *frame;
            field->redraw(m.context);
            *frame = foreground;
            if (!field->editor->binding) *field->wait_confirm_release = true;
        }
        xtr_menu_tick_timers(m);
        return true;
    }
    publish_menu_controls(field, input, course_menu);
    xtr_menu_tick_timers(m);
    field->step(m.context);
    for (unsigned left = MAX_MENU_STEPS; !xtr_frontend_field_boundary(frame->pc, *field->racing, field->race_start_stop); --left) {
        if (!left) return false;
        field->step(m.context);
    }
    if (frame->pc == XTR_FRONTEND_SHUTDOWN) field->shutdown(m.context);
    return true;
}
