#include "sdl_view.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #test, SDL_GetError()); exit(1); \
} } while (0)

static SDL_JoystickID attach(XtrSdlView *view)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "XTR virtual input test";
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    CHECK(id && SDL_IsGamepad(id));
    xtr_sdl_gamepad_change(view, id, true);
    return id;
}

int main(void)
{
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    int count = 0;
    SDL_JoystickID *devices = SDL_GetGamepads(&count);
    CHECK(devices);
    XtrSdlView *view = xtr_sdl_view_create("XTR virtual input", 320, 256);
    CHECK(view != NULL);
    /* Empty only the test window's slots. Leave real devices connected. */
    for (int i = 0; i < count; ++i) xtr_sdl_gamepad_change(view, devices[i], false);
    SDL_free(devices);
    const SDL_JoystickID primary = attach(view), secondary = attach(view);
    const SDL_JoystickID third = attach(view), fourth = attach(view);
    SDL_Joystick *one = SDL_OpenJoystick(primary), *two = SDL_OpenJoystick(secondary);
    CHECK(one && two);
    CHECK(SDL_SetJoystickVirtualAxis(one, SDL_GAMEPAD_AXIS_LEFTY, -24000));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_EAST, true));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_WEST, true));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_NORTH, true));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true));
    CHECK(SDL_SetJoystickVirtualButton(two, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true));
    CHECK(SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_BACK, true));
    SDL_UpdateJoysticks();

    const XtrInputFrame input = xtr_sdl_input(view, xtr_sdl_raw_key(SDL_SCANCODE_I));
    CHECK(input.port[1] == (1 | 16 | 32 | 64 | 128 | XTR_PAD_SHOULDERS) && input.port[0] == 4);
    CHECK(input.navigation == (1 | 16 | XTR_INPUT_PAUSE) && input.pressed_key == 0x17);
    CHECK(!input.port[2] && !input.port[3]);
    CHECK(input.connected_ports == XTR_PAD_ALL_PORTS); /* Idle pads are still connected. */

    xtr_sdl_gamepad_change(view, primary, false);
    SDL_CloseJoystick(one);
    CHECK(SDL_DetachVirtualJoystick(primary));
    const XtrInputFrame after = xtr_sdl_input(view, 0);
    CHECK(after.port[1] == 0 && after.port[0] == 4);
    CHECK(after.connected_ports == (XTR_PAD_ALL_PORTS & ~(1u << 1)));
    CHECK(!(after.navigation & XTR_INPUT_PAUSE));
    CHECK(SDL_SetJoystickVirtualButton(two, SDL_GAMEPAD_BUTTON_BACK, true));
    SDL_UpdateJoysticks();
    const XtrInputFrame back = xtr_sdl_input(view, 0);
    CHECK(back.port[0] == 4 && back.navigation == XTR_INPUT_PAUSE && back.pressed_key == 0);

    SDL_CloseJoystick(two);
    static uint32_t menu[320 * 256];
    menu[0] = 0xffff0000u;
    XtrDisplayRect picture = xtr_aspect_fit_picture(320, 256, 1916, 2040, true);
    CHECK(picture.width == 1916 && picture.height == 1533);
    CHECK(xtr_sdl_view_present_menu(view, menu, 320, 256, 320, picture));
    CHECK(xtr_sdl_view_present_menu(view, menu, 320, 256, 320, picture));
    menu[91 * 320 + 37] = 0xff00ff00u;
    CHECK(xtr_sdl_view_present_menu(view, menu, 320, 256, 320, picture));
    picture = xtr_aspect_fit_picture(320, 256, 349, 290, true);
    menu[0] = 0xff0000ffu;
    CHECK(xtr_sdl_view_present_menu(view, menu, 320, 256, 320, picture));
    CHECK(xtr_sdl_view_recreate_textures(view));
    CHECK(xtr_sdl_view_present_menu(view, menu, 320, 256, 320, picture));
    xtr_sdl_view_destroy(view);
    CHECK(SDL_DetachVirtualJoystick(secondary));
    CHECK(SDL_DetachVirtualJoystick(third));
    CHECK(SDL_DetachVirtualJoystick(fourth));
    SDL_Quit();
    return 0;
}
