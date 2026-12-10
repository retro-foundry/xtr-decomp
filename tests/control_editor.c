#include "control_editor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(v) do { if (!(v)) { fprintf(stderr, "line %d: %s\n", __LINE__, #v); abort(); } } while (0)

static void test_local_pads(void)
{
    const uint8_t stock[XTR_CONTROL_MAP_BYTES] = {
        1, 0, 0, 0, 1, 2, 4, 8, 16, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 1, 2, 4, 8, 16, 0, 0, 0, 0, 0,
        2, 0, 0, 0, 16, 32, 54, 55, 100, 0, 0, 0, 0, 0,
        2, 0, 0, 0, 97, 101, 29, 30, 103, 0, 0, 0, 0, 0,
    };
    uint8_t stored[XTR_CONTROL_MAP_BYTES], scratch[XTR_CONTROL_MAP_BYTES];
    memcpy(stored, stock, sizeof stored);
    CHECK(xtr_local_control_map(stored, stock, 3, scratch) == stored);
    const uint8_t *map = xtr_local_control_map(stored, stock, 7, scratch);
    CHECK(map == scratch && map[28] == 3 && map[42] == XTR_CONTROL_KEYBOARD);
    map = xtr_local_control_map(stored, stock, XTR_PAD_ALL_PORTS, scratch);
    CHECK(map == scratch && map[28] == 3 && map[42] == 4);
    CHECK(!memcmp(map + 32, stock + 4, XTR_CONTROL_ASSIGNMENTS));
    CHECK(!memcmp(map + 46, stock + 4, XTR_CONTROL_ASSIGNMENTS));
    const XtrInputFrame in = {.port = {2, 1, 4, 8}};
    CHECK(xtr_sample_frontend_players(map, &in) == 0x08040201);
    CHECK(!memcmp(stored, stock, sizeof stored));

    /* A custom keyboard layout and an explicitly claimed socket take priority. */
    stored[32] ^= 1;
    stored[0] = 4;
    CHECK(xtr_local_control_map(stored, stock, XTR_PAD_ALL_PORTS, scratch) == stored);
}

int main(void)
{
    test_local_pads();
    uint8_t map[56] = {1, 0, 0, 0, 1, 2, 4, 8, 16, 0, 0, 0, 0, 0,
                       0, 1, 0xff, 0, 1, 2, 4, 8, 16, 0, 0, 0, 0, 0,
                       2, 0, 0, 0, 0x10, 0x20, 0x36, 0x37, 0x64};
    XtrControlEditor state = {0};
    CHECK(!xtr_editor_player(&state, -1));
    CHECK(xtr_editor_player(&state, 4) && state.player == 3);
    CHECK(xtr_editor_player(&state, -4) && state.player == 0);
    CHECK(xtr_editor_device(&state, map, -1, false));
    CHECK(map[0] == 0 && map[1] == 1 && map[2] == 0xff && map[14] == 1 && map[15] == 0);
    CHECK(xtr_editor_device(&state, map, 2, false) && map[0] == 2 && xtr_editor_icon(map) == 3);
    CHECK(!xtr_editor_device(&state, map, 1, false));
    CHECK(map[1] == 1 && map[2] == 0xff && map[4] == 0);
    xtr_editor_flag(&state, map, 2, -1);
    xtr_editor_flag(&state, map, 3, 1);
    CHECK(!map[2] && map[3] == 0xff);

    uint8_t labels[XTR_CONTROL_KEYS] = {0};
    labels[0x45] = 0xff;
    XtrInputFrame in = {0};
    const uint8_t keys[] = {0x17, 0x27, 0x26, 0x28, 0x40};
    const char sequence[] = "ikjl ";
    xtr_editor_begin(&state, map);
    CHECK(!xtr_editor_bind(&state, map, &in, labels));
    in.pressed_key = 0x20; // A is already used by player three.
    CHECK(!xtr_editor_bind(&state, map, &in, labels));
    in.pressed_key = 0x45; // Not admitted by the original label table.
    CHECK(!xtr_editor_bind(&state, map, &in, labels));
    for (unsigned i = 0; i < 5; ++i) {
        in.pressed_key = xtr_replay_raw_key(sequence[i]);
        CHECK(in.pressed_key == keys[i] && xtr_editor_bind(&state, map, &in, labels));
        CHECK(!xtr_editor_bind(&state, map, &in, labels)); // Cannot bind a key twice.
    }
    CHECK(!state.binding && !memcmp(map + 4, keys, 5));
    CHECK(xtr_editor_device(&state, map, 2, true) && map[0] == 4 && map[4] == 1);
    xtr_editor_begin(&state, map);
    in.port[3] = 1 << 4;
    CHECK(!xtr_editor_bind(&state, map, &in, labels));
    const unsigned physical[] = {4, 3, 2, 1, 0};
    for (unsigned i = 0; i < 5; ++i) {
        in.port[3] = 0;
        CHECK(!xtr_editor_bind(&state, map, &in, labels));
        in.port[3] = (uint16_t)(1u << physical[i]);
        CHECK(xtr_editor_bind(&state, map, &in, labels));
        CHECK(!xtr_editor_bind(&state, map, &in, labels));
    }
    CHECK(!state.binding && map[4] == 16 && map[8] == 1);

    /* With CD-32 selected the four face buttons can be chosen separately. */
    map[0] = 1;
    map[1] = XTR_PAD_CD32;
    for (unsigned face = 4; face < 8; ++face) {
        xtr_editor_begin(&state, map);
        state.action = 4;
        in.port[1] = 0;
        CHECK(!xtr_editor_bind(&state, map, &in, labels));
        in.port[1] = (uint16_t)(1u << face);
        CHECK(xtr_editor_bind(&state, map, &in, labels));
        CHECK(!state.binding && map[4 + face] == 16);
        for (unsigned other = 4; other < 8; ++other)
            if (other != face) CHECK(map[4 + other] == 0);
    }
    map[1] = XTR_PAD_ONE_BUTTON;
    CHECK(xtr_editor_type(&state, map, 1) && map[1] == XTR_PAD_TWO_BUTTONS);
    CHECK(xtr_editor_type(&state, map, 1) && map[1] == XTR_PAD_FOUR_BUTTONS);
    CHECK(xtr_editor_type(&state, map, 1) && map[1] == XTR_PAD_CD32);
    CHECK(!xtr_editor_type(&state, map, 1));
    CHECK(xtr_editor_type(&state, map, -3) && map[1] == XTR_PAD_ONE_BUTTON);

    const uint16_t modern[] = {16, 2, 4, 8, 128};
    xtr_editor_begin(&state, map);
    for (unsigned action = 0; action < XTR_CONTROL_ACTIONS; ++action) {
        in.port[1] = 0;
        CHECK(!xtr_editor_bind(&state, map, &in, labels));
        in.port[1] = modern[action];
        CHECK(xtr_editor_bind(&state, map, &in, labels));
        CHECK(map[1] == (action == 4 ? XTR_PAD_FOUR_BUTTONS : XTR_PAD_ONE_BUTTON));
    }
    CHECK(!state.binding && map[8] == 1 && map[11] == 16);
    uint8_t previous[XTR_CONTROL_BYTES];
    memcpy(previous, map, sizeof previous);
    xtr_editor_begin(&state, map);
    CHECK(xtr_editor_cancel(&state, map) && !memcmp(previous, map, sizeof previous));
    CHECK(!xtr_editor_cancel(&state, map));

    const uint16_t shoulders[] = {XTR_PAD_LEFT_SHOULDER, 2, 4, 8, XTR_PAD_RIGHT_SHOULDER};
    for (unsigned port = 0; port < XTR_CONTROL_SLOTS; ++port) {
        memset(map, 0, XTR_CONTROL_BYTES);
        map[0] = (uint8_t)(port < 2 ? port : port + 1);
        in = (XtrInputFrame){0};
        xtr_editor_begin(&state, map);
        for (unsigned action = 0; action < XTR_CONTROL_ACTIONS; ++action) {
            in.port[port] = 0;
            CHECK(!xtr_editor_bind(&state, map, &in, labels));
            in.port[port] = shoulders[action];
            CHECK(xtr_editor_bind(&state, map, &in, labels));
            CHECK(!xtr_editor_bind(&state, map, &in, labels));
        }
        CHECK(!state.binding && map[12] == 1 && map[13] == 16);
        CHECK(map[1] == (port < 2 ? XTR_PAD_FOUR_BUTTONS : XTR_PAD_ONE_BUTTON));
    }
    return 0;
}
