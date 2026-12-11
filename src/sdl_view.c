#include "sdl_view.h"

#include <SDL3/SDL.h>

#ifdef _WIN32
#define COBJMACROS
#include <d3d11.h>
#endif

typedef struct {
    SDL_Texture *handle;
#ifdef _WIN32
    ID3D11Texture2D *target, *staging;
    ID3D11DeviceContext *context;
#endif
} XtrSdlTexture;

struct XtrSdlView {
    SDL_Window *window;
    SDL_Renderer *renderer;
    XtrSdlTexture texture, wide_texture;
    XtrSdlTexture menu_mip[2];
    uint32_t *menu_pixels, *menu_scratch;
    size_t menu_capacity, menu_scratch_capacity;
    int menu_columns, menu_rows, menu_level;
    int width, height, wide_columns, wide_rows;
    bool gamepads, positioned;
    SDL_Gamepad *pad[XTR_CONTROL_SLOTS];
};

static void destroy_texture(XtrSdlTexture *texture)
{
#ifdef _WIN32
    if (texture->staging) ID3D11Texture2D_Release(texture->staging);
    if (texture->context) ID3D11DeviceContext_Release(texture->context);
#endif
    if (texture->handle) SDL_DestroyTexture(texture->handle);
    *texture = (XtrSdlTexture){0};
}

static bool create_texture(SDL_Renderer *renderer, XtrSdlTexture *texture, int width, int height)
{
    texture->handle = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
    if (!texture->handle || !SDL_SetTextureScaleMode(texture->handle, SDL_SCALEMODE_NEAREST)) return false;
#ifdef _WIN32
    texture->target = SDL_GetPointerProperty(SDL_GetTextureProperties(texture->handle),
                                            SDL_PROP_TEXTURE_D3D11_TEXTURE_POINTER, NULL);
    if (texture->target) {
        /* SDL's D3D11 upload allocates a temporary staging texture on each
           update or lock. Keep one upload surface owned by this canvas. */
        ID3D11Device *device = NULL;
        ID3D11Texture2D_GetDevice(texture->target, &device);
        D3D11_TEXTURE2D_DESC desc;
        ID3D11Texture2D_GetDesc(texture->target, &desc);
        desc.BindFlags = desc.MiscFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        const HRESULT result = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture->staging);
        if (SUCCEEDED(result)) ID3D11Device_GetImmediateContext(device, &texture->context);
        ID3D11Device_Release(device);
        if (FAILED(result)) return SDL_SetError("Reserve XTR upload texture (0x%08x)", (unsigned)result);
    }
#endif
    return true;
}

static bool upload(const XtrSdlTexture *texture, const uint32_t *pixels, int width, int height, unsigned pitch)
{
    const unsigned row_bytes = (unsigned)width * sizeof *pixels;
#ifdef _WIN32
    if (texture->staging) {
        D3D11_MAPPED_SUBRESOURCE map;
        ID3D11Resource *staging = (ID3D11Resource *)texture->staging;
        const HRESULT result = ID3D11DeviceContext_Map(texture->context, staging, 0, D3D11_MAP_WRITE, 0, &map);
        if (FAILED(result)) return SDL_SetError("Map XTR upload texture (0x%08x)", (unsigned)result);
        if (map.RowPitch == row_bytes && pitch == (unsigned)width)
            SDL_memcpy(map.pData, pixels, (size_t)row_bytes * height);
        else for (int y = 0; y < height; ++y)
            SDL_memcpy((uint8_t *)map.pData + (size_t)y * map.RowPitch, pixels + (size_t)y * pitch, row_bytes);
        ID3D11DeviceContext_Unmap(texture->context, staging, 0);
        ID3D11DeviceContext_CopyResource(texture->context, (ID3D11Resource *)texture->target, staging);
        return true;
    }
#else
    (void)height;
    (void)row_bytes;
#endif
    return SDL_UpdateTexture(texture->handle, NULL, pixels, (int)(pitch * sizeof *pixels));
}

void xtr_sdl_view_destroy(XtrSdlView *view)
{
    if (!view) return;
    for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i)
        if (view->pad[i]) SDL_CloseGamepad(view->pad[i]);
    if (view->gamepads) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    destroy_texture(&view->texture);
    destroy_texture(&view->wide_texture);
    for (int i = 0; i < 2; ++i) destroy_texture(&view->menu_mip[i]);
    SDL_free(view->menu_pixels);
    SDL_free(view->menu_scratch);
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
    if (!create_texture(view->renderer, &view->texture, width, height) ||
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
    return upload(&view->texture, pixels, view->width, view->height, (unsigned)view->width) &&
           SDL_RenderClear(view->renderer) &&
           SDL_RenderTexture(view->renderer, view->texture.handle, NULL, NULL) &&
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
    return SDL_SetWindowFullscreen(view->window, !xtr_sdl_view_is_fullscreen(view)) && SDL_SyncWindow(view->window);
}

bool xtr_sdl_view_is_fullscreen(const XtrSdlView *view)
{
    return (SDL_GetWindowFlags(view->window) & SDL_WINDOW_FULLSCREEN) != 0;
}

XtrDisplayRate xtr_sdl_view_refresh(const XtrSdlView *view)
{
    const SDL_DisplayID display = SDL_GetDisplayForWindow(view->window);
    const SDL_DisplayMode *mode = display ? SDL_GetCurrentDisplayMode(display) : NULL;
    if (mode && mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0 &&
        (uint64_t)mode->refresh_rate_numerator <= (uint64_t)XTR_NS_PER_SECOND * mode->refresh_rate_denominator)
        return (XtrDisplayRate){(unsigned)mode->refresh_rate_numerator, (unsigned)mode->refresh_rate_denominator};
    if (mode && mode->refresh_rate >= 1.f && mode->refresh_rate < (float)XTR_NS_PER_SECOND)
        return (XtrDisplayRate){(unsigned)(mode->refresh_rate + 0.5f), 1};
    return (XtrDisplayRate){60, 1};
}

bool xtr_sdl_view_prepare_canvas(XtrSdlView *view, int columns, int rows)
{
    const bool expanded = columns != view->width || rows != view->height;
    if (expanded && (columns != view->wide_columns || rows != view->wide_rows)) {
        destroy_texture(&view->wide_texture);
        view->wide_columns = view->wide_rows = 0;
        if (!create_texture(view->renderer, &view->wide_texture, columns, rows)) return false;
        view->wide_columns = columns;
        view->wide_rows = rows;
    }
    return true;
}

bool xtr_sdl_view_recreate_textures(XtrSdlView *view)
{
    destroy_texture(&view->texture);
    destroy_texture(&view->wide_texture);
    for (int i = 0; i < 2; ++i) destroy_texture(&view->menu_mip[i]);
    view->wide_columns = view->wide_rows = 0;
    return create_texture(view->renderer, &view->texture, view->width, view->height);
}

static bool reserve_pixels(uint32_t **pixels, size_t *capacity, size_t count)
{
    if (count <= *capacity) return true;
    uint32_t *next = SDL_realloc(*pixels, count * sizeof *next);
    if (!next) return false;
    *pixels = next;
    *capacity = count;
    return true;
}

/* Match web/display.js: box-filter the virtual 12x nearest image at
   each mip level, then let SDL do the bilinear samples and mip blend.
   Only fractional menu upscales reach this code. */
static bool menu_mip(XtrSdlView *view, int slot, int step, int columns, int rows,
                     int first_row, int past_row)
{
    enum { factor = 12 };
    const int w = columns * factor / step, h = rows * factor / step;
    XtrSdlTexture *mip = &view->menu_mip[slot];
    if (!mip->handle && (!create_texture(view->renderer, mip, w, h) ||
                        !SDL_SetTextureScaleMode(mip->handle, SDL_SCALEMODE_LINEAR))) return false;
    if (!reserve_pixels(&view->menu_scratch, &view->menu_scratch_capacity, (size_t)w * h)) return false;
    const int start = first_row * factor / step;
    const int end = SDL_min(h, (past_row * factor + step - 1) / step);
    if (step <= 4) {
        const int repeat = factor / step;
        for (int sy = first_row; sy < past_row; ++sy) {
            uint32_t *row = view->menu_scratch + (size_t)sy * repeat * w;
            const uint32_t *src = view->menu_pixels + (size_t)sy * columns;
            for (int x = 0; x < columns; ++x)
                for (int i = 0; i < repeat; ++i) row[x * repeat + i] = src[x];
            for (int i = 1; i < repeat; ++i)
                SDL_memcpy(row + (size_t)i * w, row, (size_t)w * sizeof *row);
        }
    } else for (int y = start; y < end; ++y) {
        const int sy = y * step / factor, ey = (y * step + step - 1) / factor;
        const unsigned wy = sy == ey ? 0 : (y + 1) * step - (sy + 1) * factor;
        for (int x = 0; x < w; ++x) {
            const int sx = x * step / factor, ex = (x * step + step - 1) / factor;
            const unsigned wx = sx == ex ? 0 : (x + 1) * step - (sx + 1) * factor;
            const uint32_t *p = view->menu_pixels;
            const uint32_t a = p[sy * columns + sx], b = p[sy * columns + ex];
            const uint32_t c = p[ey * columns + sx], d = p[ey * columns + ex];
            uint32_t colour = 0xff000000u;
            for (unsigned s = 0; s < 24; s += 8) {
                const unsigned top = ((a >> s) & 255u) * (step - wx) + ((b >> s) & 255u) * wx;
                const unsigned bot = ((c >> s) & 255u) * (step - wx) + ((d >> s) & 255u) * wx;
                colour |= ((top * (step - wy) + bot * wy + step * step / 2) / (step * step)) << s;
            }
            view->menu_scratch[y * w + x] = colour;
        }
    }
    if (start >= end) return true;
    if (start == 0 && end == h) return upload(mip, view->menu_scratch, w, h, (unsigned)w);
    const SDL_Rect rect = {0, start, w, end - start};
    return SDL_UpdateTexture(mip->handle, &rect, view->menu_scratch + (size_t)start * w,
                             (int)((size_t)w * sizeof *view->menu_scratch));
}

bool xtr_sdl_view_present_menu(XtrSdlView *view, const uint32_t *pixels, int columns, int rows,
                              unsigned pitch, XtrDisplayRect dest)
{
    if (columns <= 0 || rows <= 0 || pitch < (unsigned)columns)
        return SDL_SetError("Invalid XTR menu dimensions");
    if (dest.width < columns || dest.height < rows ||
        (dest.width % columns == 0 && dest.height % rows == 0))
        return xtr_sdl_view_present_pitched(view, pixels, columns, rows, pitch, dest);
    const double x = 12.0 * columns / dest.width, y = 12.0 * rows / dest.height;
    const double ratio = x > y ? x : y;
    const double lod = ratio > 1.0 ? SDL_log(ratio) / SDL_log(2.0) : 0.0;
    const int level = (int)lod;
    const Uint8 blend = (Uint8)((lod - level) * 255.0 + 0.5);
    const bool layout_changed = columns != view->menu_columns || rows != view->menu_rows ||
                                level != view->menu_level;
    const bool rebuild = layout_changed || !view->menu_mip[0].handle || !view->menu_mip[1].handle;
    if (layout_changed)
        for (int i = 0; i < 2; ++i) destroy_texture(&view->menu_mip[i]);
    if (!reserve_pixels(&view->menu_pixels, &view->menu_capacity, (size_t)columns * rows)) return false;
    int first_row = rows, past_row = 0;
    for (int row = 0; row < rows; ++row)
        if (rebuild || SDL_memcmp(view->menu_pixels + (size_t)row * columns, pixels + (size_t)row * pitch,
                               (size_t)columns * sizeof *pixels)) {
            SDL_memcpy(view->menu_pixels + (size_t)row * columns, pixels + (size_t)row * pitch,
                       (size_t)columns * sizeof *pixels);
            first_row = SDL_min(first_row, row);
            past_row = row + 1;
        }
    if (first_row < past_row &&
        (!menu_mip(view, 0, 1 << level, columns, rows, first_row, past_row) ||
         !menu_mip(view, 1, 2 << level, columns, rows, first_row, past_row))) return false;
    view->menu_columns = columns;
    view->menu_rows = rows;
    view->menu_level = level;
    if (!view->positioned) {
        if (!SDL_SetRenderLogicalPresentation(view->renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED)) return false;
        view->positioned = true;
    }
    SDL_Texture *first = view->menu_mip[0].handle, *second = view->menu_mip[1].handle;
    const SDL_FRect dst = {(float)dest.x, (float)dest.y, (float)dest.width, (float)dest.height};
    return SDL_RenderClear(view->renderer) && SDL_SetTextureBlendMode(first, SDL_BLENDMODE_NONE) &&
           SDL_RenderTexture(view->renderer, first, NULL, &dst) &&
           (!blend || (SDL_SetTextureBlendMode(second, SDL_BLENDMODE_BLEND) &&
                       SDL_SetTextureAlphaMod(second, blend) &&
                       SDL_RenderTexture(view->renderer, second, NULL, &dst))) &&
           SDL_RenderPresent(view->renderer);
}

bool xtr_sdl_view_present_canvas(XtrSdlView *view, const uint32_t *pixels, int columns, int rows, XtrDisplayRect dest)
{
    return xtr_sdl_view_present_pitched(view, pixels, columns, rows, (unsigned)columns, dest);
}

bool xtr_sdl_view_present_pitched(XtrSdlView *view, const uint32_t *pixels, int columns, int rows, unsigned pitch,
                                 XtrDisplayRect dest)
{
    if (pitch < (unsigned)columns) return SDL_SetError("Invalid XTR texture upload pitch");
    if (!view->positioned) {
        if (!SDL_SetRenderLogicalPresentation(view->renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED)) return false;
        view->positioned = true;
    }
    if (!xtr_sdl_view_prepare_canvas(view, columns, rows)) return false;
    const bool expanded = columns != view->width || rows != view->height;
    const XtrSdlTexture *texture = expanded ? &view->wide_texture : &view->texture;
    const SDL_FRect dst = {(float)dest.x, (float)dest.y, (float)dest.width, (float)dest.height};
    const SDL_FRect src = {0, 0, (float)(dest.source_width ? dest.source_width : columns),
                                (float)(dest.source_height ? dest.source_height : rows)};
    return upload(texture, pixels, columns, rows, pitch) &&
           SDL_RenderClear(view->renderer) &&
           SDL_RenderTexture(view->renderer, texture->handle, &src, &dst) &&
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
    for (unsigned i = 0; i < XTR_CONTROL_SLOTS; ++i) {
        frame.port[i] = pad_bits(view->pad[i]);
        if (view->pad[i]) {
            frame.connected_ports |= (uint8_t)(1u << i);
            if (SDL_GetGamepadButton(view->pad[i], SDL_GAMEPAD_BUTTON_BACK))
                frame.navigation |= XTR_INPUT_PAUSE;
        }
    }
    if (!view->pad[1]) frame.port[1] |= frame.navigation & 31u;
    else frame.navigation |= (uint8_t)(frame.port[1] & 31u);
    return frame;
}
