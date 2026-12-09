#ifndef XTR_SDL_VIEW_H
#define XTR_SDL_VIEW_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XtrSdlView XtrSdlView;

enum { XTR_SDL_ESCAPE = 32, XTR_SDL_HELP = 64 };

XtrSdlView *xtr_sdl_view_create(const char *title, int width, int height);
void xtr_sdl_view_destroy(XtrSdlView *view);
bool xtr_sdl_view_present(const XtrSdlView *view, const uint32_t *pixels);
uint8_t xtr_sdl_game_keys(void);

#ifdef __cplusplus
}
#endif

#endif
