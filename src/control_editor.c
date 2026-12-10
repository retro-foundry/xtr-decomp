#include "control_editor.h"
#include <string.h>

uint32_t xtr_sample_frontend_players(const uint8_t *map, const XtrInputFrame *input)
{
    uint32_t packed = 0;
    for (unsigned player = 0; player < XTR_CONTROL_SLOTS; ++player) {
        const uint8_t *record = map + player * XTR_CONTROL_BYTES;
        unsigned bits = 0;
        if (record[0] == XTR_CONTROL_KEYBOARD) {
            for (unsigned action = 0; action < XTR_CONTROL_ACTIONS; ++action) {
                const unsigned key = record[4 + action];
                if (key && key < XTR_CONTROL_KEYS && input->key[key]) bits |= 1u << action;
            }
        } else {
            const unsigned port = record[0] < 2 ? record[0] : record[0] - 1u;
            if (port < XTR_CONTROL_SLOTS) {
                // The frontend uses raw directions and Fire for pads. The
                // remapped pad assignments are used separately by Race.
                bits = input->port[port] & 31u;
                if (port < 2) {
                    // Resolve contradictory axes as the original JOY decoder does.
                    if (bits & 8) bits &= ~4u;
                    if (bits & 2) bits &= ~1u;
                }
            }
        }
        // The original field sampler keeps only the first active action per
        // player, in accelerate, brake, left, right, fire order.
        packed |= (uint32_t)(bits & (0u - bits)) << (8 * player);
    }
    return packed;
}

static uint8_t *slot(XtrControlEditor *ed, uint8_t *map)
{
    return map + ed->player * XTR_CONTROL_BYTES;
}

static unsigned shifted(unsigned value, int step, unsigned limit)
{
    int target = (int)value + step;
    return target <= 0 ? 0 : (unsigned)target >= limit ? limit - 1 : (unsigned)target;
}

bool xtr_editor_player(XtrControlEditor *ed, int step)
{
    const unsigned next = shifted(ed->player, step, XTR_CONTROL_SLOTS);
    if (next == ed->player) return false;
    ed->player = next;
    return true;
}

static void default_pad_actions(uint8_t *record)
{
    for (unsigned i = 0; i < XTR_CONTROL_ASSIGNMENTS; ++i)
        record[4 + i] = i < XTR_CONTROL_ACTIONS ? (uint8_t)(1u << i) : 0;
}

const uint8_t *xtr_local_control_map(const uint8_t *stored, const uint8_t *stock, uint8_t connected,
                                    uint8_t scratch[XTR_CONTROL_MAP_BYTES])
{
    /* The first two players already have pad defaults. Replace only the
       bundled keyboard defaults for players 3 and 4 with free local pads. */
    unsigned available = connected & XTR_PAD_EXTRA_PORTS;
    if (!stock || !available) return stored;
    for (unsigned p = 0; p < XTR_CONTROL_SLOTS; ++p) {
        const uint8_t device = stored[p * XTR_CONTROL_BYTES];
        if (device == 3 || device == 4) available &= ~(1u << (device - 1));
    }
    const uint8_t *effective = stored;
    for (unsigned p = 2; p < XTR_CONTROL_SLOTS; ++p) {
        const unsigned offset = p * XTR_CONTROL_BYTES;
        if (!(available & (1u << p)) || stored[offset] != XTR_CONTROL_KEYBOARD ||
            memcmp(stored + offset, stock + offset, XTR_CONTROL_BYTES)) continue;
        if (effective == stored) memcpy(scratch, stored, XTR_CONTROL_MAP_BYTES);
        effective = scratch;
        scratch[offset] = (uint8_t)(p + 1);
        default_pad_actions(scratch + offset);
    }
    return effective;
}

bool xtr_editor_device(XtrControlEditor *ed, uint8_t *map, int step, bool adaptor)
{
    uint8_t *record = slot(ed, map);
    const unsigned next = shifted(record[0], step, adaptor ? 5 : 3);
    if (next == record[0]) return false;
    if (next == XTR_CONTROL_KEYBOARD) {
        record[0] = XTR_CONTROL_KEYBOARD;
        memset(record + 4, 0, XTR_CONTROL_ASSIGNMENTS);
        return true;
    }
    // A physical socket belongs to one player. The original exchanges
    // the entire records when the new socket is already assigned.
    for (unsigned p = 0; p < XTR_CONTROL_SLOTS; ++p) {
        uint8_t *other = map + XTR_CONTROL_BYTES * p;
        if (p != ed->player && other[0] == next) {
            for (unsigned i = 0; i < XTR_CONTROL_BYTES; ++i) {
                uint8_t old = record[i];
                record[i] = other[i];
                other[i] = old;
            }
            return true;
        }
    }
    record[0] = (uint8_t)next;
    default_pad_actions(record);
    return true;
}

bool xtr_editor_type(XtrControlEditor *ed, uint8_t *map, int step)
{
    uint8_t *record = slot(ed, map);
    static const uint8_t types[] = {XTR_PAD_ONE_BUTTON, XTR_PAD_TWO_BUTTONS, XTR_PAD_FOUR_BUTTONS, XTR_PAD_CD32};
    if (record[0] >= XTR_CONTROL_KEYBOARD || !step) return false;
    unsigned index = 0;
    while (index + 1 < sizeof types && types[index] != record[1]) ++index;
    const uint8_t next = types[shifted(index, step, sizeof types)];
    if (next == record[1]) return false;
    record[1] = (uint8_t)next;
    default_pad_actions(record);
    return true;
}

void xtr_editor_flag(XtrControlEditor *ed, uint8_t *map, unsigned byte, int step)
{
    if ((byte == 2 || byte == 3) && step)
        slot(ed, map)[byte] = step < 0 ? 0 : 0xff;
}

void xtr_editor_begin(XtrControlEditor *ed, uint8_t *map)
{
    uint8_t *record = slot(ed, map);
    memcpy(ed->before_bind, record, XTR_CONTROL_BYTES);
    memset(record + 4, 0, record[0] == XTR_CONTROL_KEYBOARD ? XTR_CONTROL_ACTIONS : XTR_CONTROL_ASSIGNMENTS);
    ed->binding = true;
    ed->armed = false;
    ed->action = 0;
}

bool xtr_editor_cancel(XtrControlEditor *ed, uint8_t *map)
{
    if (!ed->binding) return false;
    memcpy(slot(ed, map), ed->before_bind, XTR_CONTROL_BYTES);
    ed->binding = false;
    return true;
}

static bool duplicate_key(const uint8_t *map, uint8_t key)
{
    for (unsigned player = 0; player < XTR_CONTROL_SLOTS; ++player) {
        const uint8_t *record = map + player * XTR_CONTROL_BYTES;
        if (record[0] == XTR_CONTROL_KEYBOARD)
            for (unsigned action = 0; action < XTR_CONTROL_ACTIONS; ++action)
                if (record[4 + action] == key) return true;
    }
    return false;
}

bool xtr_editor_bind(XtrControlEditor *ed, uint8_t *map, const XtrInputFrame *input,
                     const uint8_t key_labels[XTR_CONTROL_KEYS])
{
    if (!ed->binding) return false;
    uint8_t *record = slot(ed, map);
    if (record[0] == XTR_CONTROL_KEYBOARD) {
        if (!ed->armed) {
            if (!input->pressed_key) ed->armed = true;
            return false;
        }
        const uint8_t key = input->pressed_key;
        if (!key || key >= XTR_CONTROL_KEYS || key_labels[key] == 0xff || duplicate_key(map, key))
            return false;
        record[4 + ed->action] = key;
    } else {
        const unsigned device = record[0] < 2 ? record[0] : record[0] - 1u;
        if (device >= XTR_CONTROL_SLOTS) return false;
        // Discover the face and shoulder buttons during redefinition even
        // in 1 BUTTON mode. The adaptor ports still share one face binding.
        const unsigned mask = device < 2 ? (1u << XTR_CONTROL_ASSIGNMENTS) - 1u : 31u | XTR_PAD_SHOULDERS;
        unsigned pressed = input->port[device] & mask;
        if (!pressed) {
            ed->armed = true;
            return false;
        }
        if (!ed->armed) return false;
        ed->armed = false;
        unsigned physical = 0;
        while (!(pressed & 1u)) {
            ++physical;
            pressed >>= 1;
        }
        if (record[4 + physical]) return false;
        if (device < 2 && record[1] <= XTR_PAD_TWO_BUTTONS && physical > 4u + record[1])
            record[1] = XTR_PAD_FOUR_BUTTONS;
        record[4 + physical] = (uint8_t)(1u << ed->action);
    }
    if (++ed->action == XTR_CONTROL_ACTIONS) ed->binding = false;
    return true;
}

unsigned xtr_editor_icon(const uint8_t *record)
{
    if (record[0] == XTR_CONTROL_KEYBOARD) return 3;
    return record[1] == XTR_PAD_ONE_BUTTON ? 1 : record[1] == XTR_PAD_TWO_BUTTONS ? 0 : 2;
}

uint8_t xtr_replay_raw_key(unsigned key)
{
    // libretro keyboard identifiers used by the original playback tapes.
    if (key >= 'A' && key <= 'Z') key = key - 'A' + 'a';
    for (unsigned i = 0; i < 10; ++i) {
        if (key == (unsigned)"1234567890"[i]) return (uint8_t)(1 + i);
        if (key == (unsigned)"qwertyuiop"[i]) return (uint8_t)(0x10 + i);
        if (i < 9 && key == (unsigned)"asdfghjkl"[i]) return (uint8_t)(0x20 + i);
        if (i < 7 && key == (unsigned)"zxcvbnm"[i]) return (uint8_t)(0x31 + i);
    }
    if (key >= 282 && key <= 291) return (uint8_t)(0x50 + key - 282);
    switch (key) {
    case ' ': return 0x40;
    case 8: return 0x41;
    case 9: return 0x42;
    case 13: return 0x44;
    case 27: return 0x45;
    case 127: return 0x46;
    case 273: return 0x4c;
    case 274: return 0x4d;
    case 275: return 0x4e;
    case 276: return 0x4f;
    case 303: return 0x61;
    case 304: return 0x60;
    case 305: case 306: return 0x63;
    case 307: return 0x65;
    case 308: return 0x64;
    case 309: case 312: return 0x67;
    case 310: case 311: return 0x66;
    case 315: case 277: return 0x5f;
    case '\\': return 0x0d;
    case '[': return 0x1a;
    case ']': return 0x1b;
    case ';': return 0x29;
    case '#': return 0x2a;
    case ',': return 0x38;
    case '.': return 0x39;
    case '/': return 0x3a;
    case 256: return 0x0f;
    case 257: return 0x1d;
    case 258: return 0x1e;
    case 259: return 0x1f;
    case 260: return 0x2d;
    case 261: return 0x2e;
    case 262: return 0x2f;
    case 263: return 0x3d;
    case 264: return 0x3e;
    case 265: return 0x3f;
    case 266: return 0x3c;
    case 267: return 0x5c;
    case 268: return 0x5d;
    case 269: return 0x4a;
    case 270: return 0x5e;
    case 271: return 0x43;
    default: return 0;
    }
}
