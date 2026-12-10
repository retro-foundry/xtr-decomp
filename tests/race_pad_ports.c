#include "race_match_control.h"
#include "race_ram.h"
#include "race_setup.h"
#include "control_editor.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(v) do { if (!(v)) { fprintf(stderr, "line %d: %s\n", __LINE__, #v); exit(1); } } while (0)

enum { BASE = 0x8dd800, BUTTONS = 0x912ce4, BUTTON_STRIDE = 0x18, STACK = 0x912c04 };

static uint8_t *span(void *unused, uint32_t address, uint32_t bytes)
{
    static uint8_t memory[0x36000];
    (void)unused;
    CHECK(address >= BASE && (uint64_t)address - BASE + bytes <= sizeof memory);
    return memory + address - BASE;
}

static uint32_t sample_ports(XtrEffectMemory memory, const uint16_t ports[4], bool hold_fire)
{
    XtrCallbackState frame = {0};
    frame.a[7] = STACK;
    xtr_match_read_ports(&frame, memory, ports, hold_fire);
    return frame.d[6];
}

static uint32_t sample(XtrEffectMemory memory, uint16_t p1, uint16_t p2, bool hold_fire)
{
    const uint16_t ports[4] = {p2, p1, 0, 0};
    return sample_ports(memory, ports, hold_fire);
}

int main(void)
{
    const XtrEffectMemory memory = {.memory = span};
    xtr_ram_write16(memory, XTR_RACE_DEVICE_MODES, UINT16_MAX);
    xtr_ram_write16(memory, XTR_RACE_DEVICE_MODES + 2, UINT16_MAX);
    xtr_ram_write32(memory, BUTTONS, 16u << 8);
    xtr_ram_write32(memory, BUTTONS + BUTTON_STRIDE, 16);
    for (unsigned face = 16; face < 256; face <<= 1) {
        CHECK(sample(memory, (uint16_t)face, 0, false) == 16);
        CHECK(sample(memory, 0, (uint16_t)face, false) == (16u << 8));
        CHECK(sample(memory, (uint16_t)face, 0, true) == 0);
    }
    CHECK(sample(memory, 256, 512, false) == 0);

    /* The 2 BUTTON and CD-32 profiles still use individually bound buttons. */
    xtr_ram_write16(memory, XTR_RACE_DEVICE_MODES + 2, 0);
    xtr_ram_write32(memory, BUTTONS + BUTTON_STRIDE + 4, 4);
    CHECK(sample(memory, 32, 0, false) == 4);
    CHECK(sample(memory, 64, 0, false) == 0);

    xtr_ram_write16(memory, XTR_RACE_DEVICE_MODES + 2, 1);
    xtr_ram_write32(memory, BUTTONS + BUTTON_STRIDE + 8, 8);
    xtr_ram_write32(memory, BUTTONS + BUTTON_STRIDE + 12, 2);
    CHECK(sample(memory, 16, 0, false) == 16);
    CHECK(sample(memory, 32, 0, false) == 4);
    CHECK(sample(memory, 64, 0, false) == 8);
    CHECK(sample(memory, 128, 0, false) == 2);

    static const uint8_t four[XTR_START_CONTROL_BYTES] = {
        1, XTR_PAD_FOUR_BUTTONS, 0, 0, 0, 0, 0, 0, 1, 2, 4, 16, 8, 4,
    };
    const XtrStartControls bindings = xtr_start_controls(four, 0);
    xtr_ram_write16(memory, XTR_RACE_DEVICE_MODES + 2, bindings.selector);
    for (unsigned i = 0; i < 6; ++i)
        xtr_ram_write32(memory, BUTTONS + BUTTON_STRIDE + 4 * i, bindings.buttons[i]);
    CHECK(sample(memory, 16, 0, false) == 1);
    CHECK(sample(memory, 128, 0, false) == 16);
    CHECK(sample(memory, 16 | 128, 0, false) == (1 | 16));
    CHECK(sample(memory, XTR_PAD_LEFT_SHOULDER, 0, false) == 8);
    CHECK(sample(memory, XTR_PAD_RIGHT_SHOULDER, 0, false) == 4);
    CHECK(sample(memory, XTR_PAD_SHOULDERS | XTR_PAD_FIRE, 0, false) == (8 | 4 | 1));

    uint8_t adapter[XTR_START_CONTROL_BYTES] = {3, XTR_PAD_ONE_BUTTON, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 1, 16};
    for (unsigned i = 2; i < 4; ++i) {
        adapter[0] = (uint8_t)(i + 1);
        const XtrStartControls binding = xtr_start_controls(adapter, i);
        xtr_ram_write16(memory, XTR_RACE_DEVICE_MODES + 4, binding.selector);
        for (unsigned b = 0; b < 6; ++b)
            xtr_ram_write32(memory, BUTTONS + BUTTON_STRIDE * binding.socket + 4 * b, binding.buttons[b]);
    }
    const uint16_t split[4] = {0, 0, XTR_PAD_LEFT_SHOULDER, XTR_PAD_RIGHT_SHOULDER | XTR_PAD_FIRE};
    CHECK(sample_ports(memory, split, false) == ((1u << 16) | (20u << 24)));
    return 0;
}
