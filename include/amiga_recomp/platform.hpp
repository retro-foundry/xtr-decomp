// The host presentation layer (AMIGA_RECOMP.md 25, and the platform backend
// in the section 3 layout).
//
// The chipset produces frames and consumes input; this is what puts one on a
// screen and reads the other from a keyboard. It is deliberately the only part
// of the runtime that knows a window exists, so the guest machine stays
// deterministic and testable without one.
#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>

#include "amiga_recomp/chipset.hpp"

namespace arecomp {

// Bit positions match the Standard Gamepad button indices in the browser API.
enum class GamepadButton : u16 {
    south = 1 << 0, east = 1 << 1, west = 1 << 2, north = 1 << 3,
    left_bumper = 1 << 4, right_bumper = 1 << 5,
    left_trigger = 1 << 6, right_trigger = 1 << 7,
    back = 1 << 8, start = 1 << 9,
    up = 1 << 12, down = 1 << 13, left = 1 << 14, right = 1 << 15,
};

struct PlatformConfig {
    std::string title = "amiga-recomp";
    // Integer scale applied to the framebuffer when opening the window. The
    // window is resizable afterwards and the picture is fitted to it.
    unsigned scale = 2;
    bool fullscreen = false;
    // Amiga pixels are not square. A PAL lores pixel is about 1.07 times as
    // wide as it is tall on a 4:3 display; the framebuffer already holds two
    // columns per lores pixel, so this corrects the remainder.
    float pixel_aspect = 1.0667f;
    // Forward host mouse and joystick state to the two Amiga game ports.
    bool forward_game_ports = true;
    // Optional host scheduler for keyboard edges. By default poll delivers
    // each edge directly to the chipset.
    std::function<void(u8, bool)> keyboard_edge;
    unsigned audio_sample_rate = 0;
    // Set false when the guest handles Escape as a game control.
    bool escape_quits = true;
    // Disable when the caller already paces frames from its guest clock.
    bool present_vsync = true;
    // Fit the initial window to the usable desktop before showing tall content.
    bool fit_window_to_display = false;
    // Optional F12 shortcut for a host-only presentation change.
    std::function<void()> switch_view;
    // Optional aggregate snapshot of the focused window's gamepads on each poll.
    // A zero mask releases their buttons, including on disconnect or focus loss.
    std::function<void(u16)> gamepad_buttons;
    // Map Ctrl to the corresponding Amiga Shift key alongside host Shift.
    bool control_for_shift = false;
    // Optional BMP bytes that stay valid until the platform opens its window.
    std::span<const u8> window_icon_bmp;
};

class Platform {
public:
    virtual ~Platform() = default;

    // Show a frame. Called from the chipset's frame callback.
    virtual void present(const Framebuffer& frame) = 0;

    // Interleaved signed 16-bit stereo at the configured sample rate.
    virtual void queue_audio(std::span<const s16>) {}

    // Pump host events and update the chipset's input state. Returns false
    // once the user has asked to quit.
    virtual bool poll(Chipset& chipset) = 0;

    [[nodiscard]] virtual bool should_quit() const = 0;

    // True for a backend that actually opens a window.
    [[nodiscard]] virtual bool is_visible() const { return false; }
};

// Creates the best backend available: SDL when it was compiled in, otherwise a
// headless one that counts frames and never blocks. A port therefore behaves
// sensibly in a test harness and in front of a person without changing code.
std::unique_ptr<Platform> create_platform(const PlatformConfig& config);

// True when this build has a windowing backend at all.
bool platform_has_display();

} // namespace arecomp
