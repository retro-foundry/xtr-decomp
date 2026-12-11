#ifndef XTR_SDL_VIEW_H
#define XTR_SDL_VIEW_H

#include <stdbool.h>
#include <stdint.h>
#include "control_editor.h"
#include "sdl_aspect.h"
#include "sdl_pacer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XtrSdlView XtrSdlView;

XtrSdlView *xtr_sdl_view_create(const char *title, int width, int height);
void xtr_sdl_view_destroy(XtrSdlView *view);
bool xtr_sdl_view_present(const XtrSdlView *view, const uint32_t *pixels);
bool xtr_sdl_view_prepare_aspect(XtrSdlView *, XtrAspect);
bool xtr_sdl_view_size(const XtrSdlView *, int *width, int *height);
bool xtr_sdl_view_fullscreen(XtrSdlView *);
bool xtr_sdl_view_is_fullscreen(const XtrSdlView *);
XtrDisplayRate xtr_sdl_view_refresh(const XtrSdlView *);
bool xtr_sdl_view_prepare_canvas(XtrSdlView *, int columns, int rows);
bool xtr_sdl_view_recreate_textures(XtrSdlView *);
bool xtr_sdl_view_present_canvas(XtrSdlView *, const uint32_t *pixels, int columns, int rows,
                                 XtrDisplayRect destination);
bool xtr_sdl_view_present_menu(XtrSdlView *, const uint32_t *, int columns, int rows,
                               unsigned pitch, XtrDisplayRect destination);
bool xtr_sdl_view_present_pitched(XtrSdlView *, const uint32_t *pixels, int columns, int rows,
                                  unsigned pitch, XtrDisplayRect destination);
uint8_t xtr_sdl_game_keys(void);
uint8_t xtr_sdl_raw_key(int scancode);
void xtr_sdl_gamepad_change(XtrSdlView *, uint32_t id, bool added);
XtrInputFrame xtr_sdl_input(const XtrSdlView *, uint8_t key_edge);

#ifdef __cplusplus
}
#endif

#endif
