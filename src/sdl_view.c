#include "sdl_view.h"

#include <SDL3/SDL.h>

struct XtrSdlView {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_Texture *wide_texture;
    int width, height, wide_columns, wide_rows;
    bool gamepads, positioned;
    SDL_Gamepad *pad[XTR_CONTROL_SLOTS];
};

void xtr_sdl_view_destroy(XtrSdlView *view)
{
    if (!view) return;
    for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i)
        if (view->pad[i]) SDL_CloseGamepad(view->pad[i]);
    if (view->gamepads) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    if (view->texture) SDL_DestroyTexture(view->texture);
    if (view->wide_texture) SDL_DestroyTexture(view->wide_texture);
    if (view->renderer) SDL_DestroyRenderer(view->renderer);
    if (view->window) SDL_DestroyWindow(view->window);
    SDL_free(view);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

XtrSdlView *xtr_sdl_view_create(const char *title, int width, int height)
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return NULL;
    XtrSdlView *view = SDL_calloc(1, sizeof *view);
    if (!view) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        SDL_OutOfMemory();
        return NULL;
    }
    view->window = SDL_CreateWindow(title, width * 2, height * 2, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!view->window) goto fail;
    if (!SDL_SetWindowMinimumSize(view->window, width, height)) goto fail;
    view->renderer = SDL_CreateRenderer(view->window, NULL);
    if (!view->renderer || !SDL_SetRenderLogicalPresentation(view->renderer, width, height,
                                                             SDL_LOGICAL_PRESENTATION_INTEGER_SCALE))
        goto fail;
    view->texture = SDL_CreateTexture(view->renderer, SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING, width, height);
    if (!view->texture || !SDL_SetTextureScaleMode(view->texture, SDL_SCALEMODE_NEAREST) ||
        !SDL_SetRenderDrawColor(view->renderer, 0, 0, 0, 255)) goto fail;
    view->width = width;
    view->height = height;
    view->gamepads = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    if (view->gamepads) {
        int count;
        SDL_JoystickID *ids = SDL_GetGamepads(&count);
        if (ids) {
            for (int i = 0; i < count; ++i) xtr_sdl_gamepad_change(view, ids[i], true);
            SDL_free(ids);
        }
    }
    return view;

fail: {
        char error[256];
        SDL_strlcpy(error, SDL_GetError(), sizeof error);
        xtr_sdl_view_destroy(view);
        SDL_SetError("%s", error);
        return NULL;
    }
}

bool xtr_sdl_view_present(const XtrSdlView *view, const uint32_t *pixels)
{
    return SDL_UpdateTexture(view->texture, NULL, pixels, view->width * (int)sizeof(uint32_t)) &&
           SDL_RenderClear(view->renderer) &&
           SDL_RenderTexture(view->renderer, view->texture, NULL, NULL) &&
           SDL_RenderPresent(view->renderer);
}

bool xtr_sdl_view_prepare_aspect(XtrSdlView *view, XtrAspect aspect)
{
    const SDL_DisplayID display = SDL_GetDisplayForWindow(view->window);
    const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(display);
    SDL_Rect usable;
    int client_w, client_h, pixels_w, pixels_h;
    if (!mode || !SDL_GetDisplayUsableBounds(display, &usable) ||
        !SDL_GetWindowSize(view->window, &client_w, &client_h) ||
        !SDL_GetWindowSizeInPixels(view->window, &pixels_w, &pixels_h)) return false;
    if (client_w <= 0 || client_h <= 0 || pixels_w <= 0 || pixels_h <= 0)
        return SDL_SetError("Invalid XTR startup window size");
    if (aspect.mode == XTR_ASPECT_AUTO)
        aspect = (XtrAspect){XTR_ASPECT_FIXED, (uint32_t)mode->w, (uint32_t)mode->h};
    /* SDL window sizes are in window coordinates. Select the UI scale
       using drawable pixels and round the request up to avoid dropping
       an entire scale tier on a fractional-density display. */
    const int usable_w = usable.w > 32 ? usable.w - 32 : usable.w;
    const int usable_h = usable.h > 64 ? usable.h - 64 : usable.h;
    const XtrDisplayRect desired = xtr_aspect_startup_window(aspect, view->width, view->height,
        (int)((int64_t)usable_w * pixels_w / client_w), (int)((int64_t)usable_h * pixels_h / client_h));
    const int width = (int)(((int64_t)desired.width * client_w + pixels_w - 1) / pixels_w);
    const int height = (int)(((int64_t)desired.height * client_h + pixels_h - 1) / pixels_h);
    if (width == client_w && height == client_h) return true;
    return SDL_SetWindowSize(view->window, width, height) && SDL_SyncWindow(view->window);
}

bool xtr_sdl_view_size(const XtrSdlView *view, int *width, int *height)
{
    return SDL_GetRenderOutputSize(view->renderer, width, height);
}

bool xtr_sdl_view_fullscreen(XtrSdlView *view)
{
    return SDL_SetWindowFullscreen(view->window, !(SDL_GetWindowFlags(view->window) & SDL_WINDOW_FULLSCREEN));
}

bool xtr_sdl_view_present_canvas(XtrSdlView *view, const uint32_t *pixels, int columns, int rows, XtrDisplayRect dest)
{
    if (!view->positioned) {
        if (!SDL_SetRenderLogicalPresentation(view->renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED)) return false;
        view->positioned = true;
    }
    const bool expanded = columns != view->width || rows != view->height;
    if (expanded && (columns != view->wide_columns || rows != view->wide_rows)) {
        SDL_DestroyTexture(view->wide_texture);
        view->wide_texture = SDL_CreateTexture(view->renderer, SDL_PIXELFORMAT_ARGB8888,
                                               SDL_TEXTUREACCESS_STREAMING, columns, rows);
        view->wide_columns = view->wide_rows = 0;
        if (!view->wide_texture || !SDL_SetTextureScaleMode(view->wide_texture, SDL_SCALEMODE_NEAREST)) return false;
        view->wide_columns = columns;
        view->wide_rows = rows;
    }
    SDL_Texture *texture = expanded ? view->wide_texture : view->texture;
    const SDL_FRect dst = {(float)dest.x, (float)dest.y, (float)dest.width, (float)dest.height};
    const SDL_FRect src = {0, 0, (float)(dest.source_width ? dest.source_width : columns),
                                (float)(dest.source_height ? dest.source_height : rows)};
    return SDL_UpdateTexture(texture, NULL, pixels, columns * (int)sizeof(uint32_t)) &&
           SDL_RenderClear(view->renderer) &&
           SDL_RenderTexture(view->renderer, texture, &src, &dst) &&
           SDL_RenderPresent(view->renderer);
}

uint8_t xtr_sdl_game_keys(void)
{
    const bool *keys = SDL_GetKeyboardState(NULL);
    return (uint8_t)((keys[SDL_SCANCODE_UP] ? 1 : 0) | (keys[SDL_SCANCODE_DOWN] ? 2 : 0) |
                     (keys[SDL_SCANCODE_LEFT] ? 4 : 0) | (keys[SDL_SCANCODE_RIGHT] ? 8 : 0) |
                     ((keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_RETURN]) ? 16 : 0) |
                     (keys[SDL_SCANCODE_ESCAPE] ? XTR_INPUT_ESCAPE : 0) |
                     ((keys[SDL_SCANCODE_HELP] || keys[SDL_SCANCODE_INSERT]) ? XTR_INPUT_HELP : 0));
}

void xtr_sdl_gamepad_change(XtrSdlView *view, uint32_t id, bool added)
{
    static const unsigned order[XTR_CONTROL_SLOTS] = {1, 0, 2, 3};
    for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i) {
        if (view->pad[i] && SDL_GetGamepadID(view->pad[i]) == id) {
            if (!added) {
                SDL_CloseGamepad(view->pad[i]);
                view->pad[i] = NULL;
            }
            return;
        }
    }
    if (added)
        for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i)
            if (!view->pad[order[i]]) {
                view->pad[order[i]] = SDL_OpenGamepad(id);
                return;
            }
}

uint8_t xtr_sdl_raw_key(int scancode)
{
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z)
        return xtr_replay_raw_key('a' + (unsigned)(scancode - SDL_SCANCODE_A));
    if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9)
        return xtr_replay_raw_key('1' + (unsigned)(scancode - SDL_SCANCODE_1));
    if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F10)
        return xtr_replay_raw_key(282 + (unsigned)(scancode - SDL_SCANCODE_F1));
    if (scancode >= SDL_SCANCODE_KP_1 && scancode <= SDL_SCANCODE_KP_9)
        return xtr_replay_raw_key(257 + (unsigned)(scancode - SDL_SCANCODE_KP_1));
    switch (scancode) {
    case SDL_SCANCODE_0: return 0x0a;
    case SDL_SCANCODE_BACKSLASH: return 0x0d;
    case SDL_SCANCODE_KP_0: return 0x0f;
    case SDL_SCANCODE_LEFTBRACKET: return 0x1a;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1b;
    case SDL_SCANCODE_SEMICOLON: return 0x29;
    case SDL_SCANCODE_APOSTROPHE: return 0x2a;
    case SDL_SCANCODE_COMMA: return 0x38;
    case SDL_SCANCODE_PERIOD: return 0x39;
    case SDL_SCANCODE_SLASH: return 0x3a;
    case SDL_SCANCODE_KP_PERIOD: return 0x3c;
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
    case SDL_SCANCODE_KP_DIVIDE: return 0x5c;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x5d;
    case SDL_SCANCODE_KP_PLUS: return 0x5e;
    case SDL_SCANCODE_HELP: case SDL_SCANCODE_INSERT: return 0x5f;
    case SDL_SCANCODE_LSHIFT: return 0x60;
    case SDL_SCANCODE_RSHIFT: return 0x61;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return 0x63;
    case SDL_SCANCODE_LALT: return 0x64;
    case SDL_SCANCODE_RALT: return 0x65;
    case SDL_SCANCODE_LGUI: return 0x66;
    case SDL_SCANCODE_RGUI: return 0x67;
    default: return 0;
    }
}

static uint16_t pad_bits(SDL_Gamepad *pad)
{
    if (!pad) return 0;
    static const SDL_GamepadButton buttons[] = {
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
        SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER
    };
    uint16_t bits = 0;
    for (unsigned i = 0; i < sizeof buttons / sizeof *buttons; ++i)
        if (SDL_GetGamepadButton(pad, buttons[i])) bits |= (uint16_t)(1u << i);
    const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    if (y < -16000) bits |= 1;
    if (y > 16000) bits |= 2;
    if (x < -16000) bits |= 4;
    if (x > 16000) bits |= 8;
    return bits;
}

XtrInputFrame xtr_sdl_input(const XtrSdlView *view, uint8_t key_edge)
{
    XtrInputFrame frame = {.pressed_key = key_edge, .navigation = xtr_sdl_game_keys()};
    int count;
    const bool *keys = SDL_GetKeyboardState(&count);
    for (int code = 0; code < count; ++code)
        if (keys[code]) {
            const uint8_t key = xtr_sdl_raw_key(code);
            if (key) frame.key[key] = 1;
        }
    for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i)
        frame.port[i] = pad_bits(view->pad[i]);
    if (!view->pad[1]) frame.port[1] |= frame.navigation & 31u;
    else frame.navigation |= (uint8_t)(frame.port[1] & 31u);
    return frame;
}
