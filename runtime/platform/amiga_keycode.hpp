#pragma once

#include <array>
#include <cstdint>
#include <utility>

namespace arecomp {

// Host key to Amiga raw key code. A game that reads the keyboard reads these
// numbers, not ASCII, so the table is the whole of the translation. -1 is a
// key the Amiga has no equivalent for, which is simply not sent.
inline int amiga_key_code(SDL_Scancode code, bool control_for_shift = false) {
    switch (code) {
    case SDL_SCANCODE_GRAVE: return 0x00;
    case SDL_SCANCODE_1: return 0x01;
    case SDL_SCANCODE_2: return 0x02;
    case SDL_SCANCODE_3: return 0x03;
    case SDL_SCANCODE_4: return 0x04;
    case SDL_SCANCODE_5: return 0x05;
    case SDL_SCANCODE_6: return 0x06;
    case SDL_SCANCODE_7: return 0x07;
    case SDL_SCANCODE_8: return 0x08;
    case SDL_SCANCODE_9: return 0x09;
    case SDL_SCANCODE_0: return 0x0a;
    case SDL_SCANCODE_MINUS: return 0x0b;
    case SDL_SCANCODE_EQUALS: return 0x0c;
    case SDL_SCANCODE_BACKSLASH: return 0x0d;
    case SDL_SCANCODE_KP_0: return 0x0f;

    case SDL_SCANCODE_Q: return 0x10;
    case SDL_SCANCODE_W: return 0x11;
    case SDL_SCANCODE_E: return 0x12;
    case SDL_SCANCODE_R: return 0x13;
    case SDL_SCANCODE_T: return 0x14;
    case SDL_SCANCODE_Y: return 0x15;
    case SDL_SCANCODE_U: return 0x16;
    case SDL_SCANCODE_I: return 0x17;
    case SDL_SCANCODE_O: return 0x18;
    case SDL_SCANCODE_P: return 0x19;
    case SDL_SCANCODE_LEFTBRACKET: return 0x1a;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1b;
    case SDL_SCANCODE_KP_1: return 0x1d;
    case SDL_SCANCODE_KP_2: return 0x1e;
    case SDL_SCANCODE_KP_3: return 0x1f;

    case SDL_SCANCODE_A: return 0x20;
    case SDL_SCANCODE_S: return 0x21;
    case SDL_SCANCODE_D: return 0x22;
    case SDL_SCANCODE_F: return 0x23;
    case SDL_SCANCODE_G: return 0x24;
    case SDL_SCANCODE_H: return 0x25;
    case SDL_SCANCODE_J: return 0x26;
    case SDL_SCANCODE_K: return 0x27;
    case SDL_SCANCODE_L: return 0x28;
    case SDL_SCANCODE_SEMICOLON: return 0x29;
    case SDL_SCANCODE_APOSTROPHE: return 0x2a;
    case SDL_SCANCODE_KP_4: return 0x2d;
    case SDL_SCANCODE_KP_5: return 0x2e;
    case SDL_SCANCODE_KP_6: return 0x2f;

    case SDL_SCANCODE_NONUSBACKSLASH: return 0x30; // ISO key next to left Shift
    case SDL_SCANCODE_Z: return 0x31;
    case SDL_SCANCODE_X: return 0x32;
    case SDL_SCANCODE_C: return 0x33;
    case SDL_SCANCODE_V: return 0x34;
    case SDL_SCANCODE_B: return 0x35;
    case SDL_SCANCODE_N: return 0x36;
    case SDL_SCANCODE_M: return 0x37;
    case SDL_SCANCODE_COMMA: return 0x38;
    case SDL_SCANCODE_PERIOD: return 0x39;
    case SDL_SCANCODE_SLASH: return 0x3a;
    case SDL_SCANCODE_KP_PERIOD: return 0x3c;
    case SDL_SCANCODE_KP_7: return 0x3d;
    case SDL_SCANCODE_KP_8: return 0x3e;
    case SDL_SCANCODE_KP_9: return 0x3f;

    case SDL_SCANCODE_SPACE: return 0x40;
    case SDL_SCANCODE_BACKSPACE: return 0x41;
    case SDL_SCANCODE_TAB: return 0x42;
    case SDL_SCANCODE_KP_ENTER: return 0x43;
    case SDL_SCANCODE_RETURN: return 0x44;
    case SDL_SCANCODE_ESCAPE: return 0x45;
    case SDL_SCANCODE_DELETE: return 0x46;
    case SDL_SCANCODE_KP_MINUS: return 0x4a;
    case SDL_SCANCODE_UP: return 0x4c;
    case SDL_SCANCODE_DOWN: return 0x4d;
    case SDL_SCANCODE_RIGHT: return 0x4e;
    case SDL_SCANCODE_LEFT: return 0x4f;

    case SDL_SCANCODE_F1: return 0x50;
    case SDL_SCANCODE_F2: return 0x51;
    case SDL_SCANCODE_F3: return 0x52;
    case SDL_SCANCODE_F4: return 0x53;
    case SDL_SCANCODE_F5: return 0x54;
    case SDL_SCANCODE_F6: return 0x55;
    case SDL_SCANCODE_F7: return 0x56;
    case SDL_SCANCODE_F8: return 0x57;
    case SDL_SCANCODE_F9: return 0x58;
    case SDL_SCANCODE_F10: return 0x59;
    case SDL_SCANCODE_KP_DIVIDE: return 0x5c;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x5d;
    case SDL_SCANCODE_KP_PLUS: return 0x5e;
    case SDL_SCANCODE_HOME: return 0x5f;          // Help

    case SDL_SCANCODE_LSHIFT: return 0x60;
    case SDL_SCANCODE_RSHIFT: return 0x61;
    case SDL_SCANCODE_CAPSLOCK: return 0x62;
    case SDL_SCANCODE_LCTRL: return control_for_shift ? 0x60 : 0x63;
    case SDL_SCANCODE_RCTRL: return control_for_shift ? 0x61 : 0x63;
    case SDL_SCANCODE_LALT: return 0x64;
    case SDL_SCANCODE_RALT: return 0x65;
    case SDL_SCANCODE_LGUI: return 0x66;
    case SDL_SCANCODE_RGUI: return 0x67;
    default: return -1;
    }
}

class AmigaKeyboard {
public:
    void edge(SDL_Scancode code, bool down, bool control_for_shift, const auto& send) {
        const int raw = amiga_key_code(code, control_for_shift);
        if (raw < 0 || std::exchange(physical_[code], down) == down) return;
        // Multiple physical keys may share one guest key, including both
        // host Ctrl keys on the standard Amiga keyboard.
        auto& count = holders_[raw];
        const bool was_down = count != 0;
        if (down) ++count;
        else --count;
        if ((count != 0) != was_down) send(static_cast<std::uint8_t>(raw), down);
    }

    void release_all(const auto& send) {
        for (std::uint8_t raw = 0; raw < holders_.size(); ++raw) {
            if (std::exchange(holders_[raw], 0) != 0) send(raw, false);
        }
        physical_.fill(false);
    }

private:
#if SDL_MAJOR_VERSION >= 3
    std::array<bool, SDL_SCANCODE_COUNT> physical_{};
#else
    std::array<bool, SDL_NUM_SCANCODES> physical_{};
#endif
    std::array<unsigned, 128> holders_{};
};

} // namespace arecomp
