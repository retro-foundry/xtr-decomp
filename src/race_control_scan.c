#include "race_control_scan.h"

enum {
    RAW_COMMAND = 0x8dd8d6, KEY_LATCHES = 0x8dd8d8, KEY_SLOTS = 6,
    KEY_BINDINGS = 0x912e14, CONTROL_WORD = 0x912c26, INITIAL_CONTROLS = 0x912c2a,
    ADAPTER_ENABLED = 0x912c32, AXIS_BINDINGS = 0x912c34, AXIS_STRIDE = 0x2c,
    BUTTON_BINDINGS = 0x912ce4, BUTTON_STRIDE = 0x18, COMMAND_LATCH = 0x912c1a,
};

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(uint8_t *p, uint32_t value)
{
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static uint32_t axis_binding(XtrEffectMemory memory, unsigned device, unsigned axis)
{
    return longword(span(memory, AXIS_BINDINGS + device * AXIS_STRIDE + axis * 4u, 4));
}

static uint32_t button_binding(XtrEffectMemory memory, unsigned device, unsigned button)
{
    return longword(span(memory, BUTTON_BINDINGS + device * BUTTON_STRIDE + button * 4u, 4));
}

static void sample_joystick(XtrEffectMemory memory, unsigned socket, uint16_t lines, XtrControlSample *sample)
{
    /* The second horizontal wire also carries the XORed vertical bit.
     * The original decoder gives down precedence if both are indicated. */
    const bool right = (lines & 2u) != 0;
    const bool left = !right && (lines & 0x200u) != 0;
    sample->axis = right ? 2 : left ? 1 : 0;
    sample->axis_down = (uint16_t)((!right) ^ (lines & 1u));
    sample->axis_up = !left;
    if (!sample->axis_down) {
        sample->axis += 8;
        sample->axis_lines = lines & 0xff01u;
    } else {
        sample->axis_lines = (lines >> 8) & 1u;
        sample->axis_up ^= sample->axis_lines;
        if (!sample->axis_up) sample->axis += 4;
    }
    sample->packed |= axis_binding(memory, socket, sample->axis);
}

static void sample_buttons(XtrEffectMemory memory, unsigned socket, const XtrControlSignals *signals,
                           XtrControlSample *sample)
{
    if (signals->fire[socket]) sample->packed |= button_binding(memory, socket, 0);
    const uint16_t mode = word(span(memory, XTR_RACE_DEVICE_MODES + socket * 2u, 2));
    if (mode & 0x8000u) return;
    if (!mode) {
        const uint16_t mask = socket ? 0x4000 : 0x0400;
        if (!(signals->pot_lines & mask)) sample->packed |= button_binding(memory, socket, 1);
        return;
    }

    /* The SDL backend supplies decoded pad buttons, not a timed CIA
     * serial poll. Map the same button bits to the original byte lanes. */
    const uint8_t bits = signals->serial_pad[socket];
    static const uint8_t buttons[] = {7, 5, 4, 3, 2};
    for (unsigned i = 0; i < sizeof buttons; ++i)
        if (bits & (1u << buttons[i])) sample->packed |= button_binding(memory, socket, 1 + i);
    if (bits & 2u) set_word(span(memory, COMMAND_LATCH, 2), 0x45);
    sample->axis = bits;
    sample->axis_lines = UINT16_MAX;
    const uint16_t serial_line = socket ? 0x4000 : 0x0400;
    sample->axis_down = bits & 1u ? (uint16_t)(signals->pot_lines & ~serial_line) :
                                   (uint16_t)(signals->pot_lines | serial_line);
}

static uint16_t parallel_axis(uint8_t active_low)
{
    return (uint16_t)((!(active_low & 8u) ? 2 : !(active_low & 4u) ? 1 : 0) +
                      (!(active_low & 2u) ? 8 : !(active_low & 1u) ? 4 : 0));
}

void xtr_publish_race_keyboard(XtrEffectMemory memory, const uint8_t *held, unsigned key_count, bool escape)
{
    /* The host samples a whole SDL field. Keep the authored raw-key
     * consumer and six held slots without the CIA keyboard IRQ. */
    /* F1--F3 are the authored camera shortcuts. Keep the driving arrows
     * as driving inputs; the camera menu handles its own navigation. */
    uint8_t command = escape ? 0x45 : 0;
    for (unsigned key = 0x50; !command && key <= 0x52 && key < key_count; ++key)
        if (held[key]) command = (uint8_t)key;
    *span(memory, RAW_COMMAND, 1) = command;
    uint8_t *keys = span(memory, KEY_LATCHES, KEY_SLOTS);
    unsigned count = 0;
    for (unsigned key = 1; key < key_count && count < KEY_SLOTS; ++key)
        if (held[key]) keys[count++] = (uint8_t)key;
    while (count < KEY_SLOTS) keys[count++] = 0;
}

XtrControlSample xtr_sample_race_controls(XtrEffectMemory memory, const XtrControlSignals *signals)
{
    XtrControlSample sample = {.packed = longword(span(memory, INITIAL_CONTROLS, 4))};
    const uint8_t *keys = span(memory, KEY_LATCHES, KEY_SLOTS);
    for (unsigned i = 0; i < KEY_SLOTS; ++i)
        if (keys[i]) sample.packed |= longword(span(memory, KEY_BINDINGS + 4u * keys[i], 4));

    sample_joystick(memory, 1, signals->joystick[1], &sample);
    sample_joystick(memory, 0, signals->joystick[0], &sample);
    sample_buttons(memory, 0, signals, &sample);
    sample_buttons(memory, 1, signals, &sample);

    if (word(span(memory, ADAPTER_ENABLED, 2))) {
        const uint8_t wires = signals->parallel_lines;
        const uint8_t swapped = (uint8_t)((wires << 4) | (wires >> 4));
        sample.axis_lines = (uint16_t)((sample.axis_lines & 0xff00u) | swapped);
        sample.packed |= axis_binding(memory, 2, parallel_axis(wires));
        sample.axis = parallel_axis(swapped);
        sample.packed |= axis_binding(memory, 3, sample.axis);
        for (unsigned i = 0; i < 2; ++i) {
            if (signals->parallel_fire[i]) sample.packed |= button_binding(memory, 2 + i, 0);
            for (unsigned side = 0; side < 2; ++side)
                if (signals->parallel_shoulders[i] & (1u << side))
                    sample.packed |= button_binding(memory, 2 + i, 4 + side);
        }
    }
    set_long(span(memory, CONTROL_WORD, 4), sample.packed);
    return sample;
}
