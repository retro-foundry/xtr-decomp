#include "sdl_view.h"

#include <SDL.h>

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
    SDL_Quit();
}

XtrSdlView *xtr_sdl_view_create(int width, int height)
{
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) return NULL;
    XtrSdlView *view = SDL_calloc(1, sizeof *view);
    if (!view) {
        SDL_Quit();
        SDL_OutOfMemory();
        return NULL;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    view->window = SDL_CreateWindow("Ultimate XTreme Racing | Arrows and Space", SDL_WINDOWPOS_CENTERED,
                                   SDL_WINDOWPOS_CENTERED, width * 3, height * 3,
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!view->window) goto fail;
    SDL_SetWindowMinimumSize(view->window, width, height);
    view->renderer = SDL_CreateRenderer(view->window, -1, SDL_RENDERER_ACCELERATED);
    if (!view->renderer) view->renderer = SDL_CreateRenderer(view->window, -1, SDL_RENDERER_SOFTWARE);
    if (!view->renderer || SDL_RenderSetLogicalSize(view->renderer, width, height) != 0 ||
        SDL_RenderSetIntegerScale(view->renderer, SDL_TRUE) != 0) goto fail;
    view->texture = SDL_CreateTexture(view->renderer, SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING, width, height);
    if (!view->texture) goto fail;
    view->pitch = width * (int)sizeof(uint32_t);
    SDL_SetRenderDrawColor(view->renderer, 0, 0, 0, 255);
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
    if (SDL_UpdateTexture(view->texture, NULL, pixels, view->pitch) != 0 ||
        SDL_RenderClear(view->renderer) != 0 ||
        SDL_RenderCopy(view->renderer, view->texture, NULL, NULL) != 0) return false;
    SDL_RenderPresent(view->renderer);
    return true;
}

uint8_t xtr_sdl_game_keys(void)
{
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    return (uint8_t)((keys[SDL_SCANCODE_UP] ? 1 : 0) | (keys[SDL_SCANCODE_DOWN] ? 2 : 0) |
                     (keys[SDL_SCANCODE_LEFT] ? 4 : 0) | (keys[SDL_SCANCODE_RIGHT] ? 8 : 0) |
                     ((keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_RETURN]) ? 16 : 0) |
                     (keys[SDL_SCANCODE_ESCAPE] ? XTR_SDL_ESCAPE : 0));
}
