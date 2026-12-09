#include "sdl_view.h"

#include <SDL3/SDL.h>

struct XtrSdlView {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int pitch;
};

void xtr_sdl_view_destroy(XtrSdlView *view)
{
    if (!view) return;
    if (view->texture) SDL_DestroyTexture(view->texture);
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
    view->window = SDL_CreateWindow(title, width * 3, height * 3, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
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
    view->pitch = width * (int)sizeof(uint32_t);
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
    return SDL_UpdateTexture(view->texture, NULL, pixels, view->pitch) &&
           SDL_RenderClear(view->renderer) &&
           SDL_RenderTexture(view->renderer, view->texture, NULL, NULL) &&
           SDL_RenderPresent(view->renderer);
}

uint8_t xtr_sdl_game_keys(void)
{
    const bool *keys = SDL_GetKeyboardState(NULL);
    return (uint8_t)((keys[SDL_SCANCODE_UP] ? 1 : 0) | (keys[SDL_SCANCODE_DOWN] ? 2 : 0) |
                     (keys[SDL_SCANCODE_LEFT] ? 4 : 0) | (keys[SDL_SCANCODE_RIGHT] ? 8 : 0) |
                     ((keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_RETURN]) ? 16 : 0) |
                     (keys[SDL_SCANCODE_ESCAPE] ? XTR_SDL_ESCAPE : 0) |
                     ((keys[SDL_SCANCODE_HELP] || keys[SDL_SCANCODE_INSERT]) ? XTR_SDL_HELP : 0));
}
