#ifndef XTR_CONTROL_EDITOR_H
#define XTR_CONTROL_EDITOR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_CONTROL_SLOTS = 4, XTR_CONTROL_BYTES = 14, XTR_CONTROL_ACTIONS = 5,
    XTR_CONTROL_MAP_BYTES = XTR_CONTROL_SLOTS * XTR_CONTROL_BYTES,
    XTR_PAD_ALL_PORTS = (1 << XTR_CONTROL_SLOTS) - 1,
    XTR_PAD_EXTRA_PORTS = (1 << 2) | (1 << 3),
    XTR_CONTROL_ASSIGNMENTS = 10, XTR_CONTROL_KEYBOARD = 2,
    XTR_CONTROL_KEYS = 0x70,
    XTR_INPUT_ESCAPE = 32, XTR_INPUT_HELP = 64, XTR_INPUT_PAUSE = 128,
    XTR_PAD_FIRE = 1 << 4, XTR_PAD_EAST = 1 << 5, XTR_PAD_EXTRA_FACE_BUTTONS = 0xe0,
    XTR_PAD_LEFT_SHOULDER = 1 << 8, XTR_PAD_RIGHT_SHOULDER = 1 << 9,
    XTR_PAD_SHOULDERS = XTR_PAD_LEFT_SHOULDER | XTR_PAD_RIGHT_SHOULDER,
    XTR_PAD_ONE_BUTTON = 0, XTR_PAD_TWO_BUTTONS = 1, XTR_PAD_CD32 = 2,
    XTR_PAD_FOUR_BUTTONS = 3, /* Port addition. Keep the original save values above. */
};

typedef struct {
    unsigned player, action;
    bool binding, armed;
    uint8_t before_bind[XTR_CONTROL_BYTES];
} XtrControlEditor;

typedef struct {
    uint16_t port[XTR_CONTROL_SLOTS]; // Physical device order as shown in Change Controls.
    uint8_t key[XTR_CONTROL_KEYS];    // Original raw key index, normalized to 0 or 1.
    uint8_t pressed_key;             // A key edge retained until the next game field.
    uint8_t navigation;
    uint8_t connected_ports;        // Local physical pads, including idle ones.
} XtrInputFrame;

/* Returns stored or a transient map in scratch. Never changes the saved bindings. */
const uint8_t *xtr_local_control_map(const uint8_t *stored, const uint8_t *stock, uint8_t connected,
                                    uint8_t scratch[XTR_CONTROL_MAP_BYTES]);
uint32_t xtr_sample_frontend_players(const uint8_t *map, const XtrInputFrame *);
bool xtr_editor_player(XtrControlEditor *, int step);
bool xtr_editor_device(XtrControlEditor *, uint8_t *, int step, bool adaptor);
bool xtr_editor_type(XtrControlEditor *, uint8_t *, int step);
void xtr_editor_flag(XtrControlEditor *, uint8_t *, unsigned byte, int step);
void xtr_editor_begin(XtrControlEditor *, uint8_t *);
bool xtr_editor_cancel(XtrControlEditor *, uint8_t *);
bool xtr_editor_bind(XtrControlEditor *, uint8_t *, const XtrInputFrame *,
                     const uint8_t key_labels[XTR_CONTROL_KEYS]);
unsigned xtr_editor_icon(const uint8_t *slot);
uint8_t xtr_replay_raw_key(unsigned key);

#ifdef __cplusplus
}
#endif
#endif
