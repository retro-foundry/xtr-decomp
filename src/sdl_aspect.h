#ifndef XTR_SDL_ASPECT_H
#define XTR_SDL_ASPECT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { XTR_ASPECT_ORIGINAL, XTR_ASPECT_AUTO, XTR_ASPECT_FIXED } XtrAspectMode;
typedef struct { XtrAspectMode mode; uint32_t width, height; } XtrAspect;
typedef struct { int x, y, width, height, source_width, source_height; } XtrDisplayRect;

bool xtr_aspect_parse(const char *, XtrAspect *);
/* Zero indicates that the requested canvas exceeds the native renderer limit. */
unsigned xtr_aspect_columns(XtrAspect, int output_width, int output_height);
XtrDisplayRect xtr_aspect_fit(XtrAspect, int output_width, int output_height);
XtrDisplayRect xtr_aspect_race_fit(XtrAspect, int output_width, int output_height);
XtrDisplayRect xtr_aspect_fit_ui(int source_width, int source_height, int output_width, int output_height);
XtrDisplayRect xtr_aspect_fit_picture(int width, int height, int output_width, int output_height, bool fullscreen);
XtrDisplayRect xtr_aspect_startup_window(XtrAspect, int menu_width, int menu_height, int usable_width, int usable_height);

#ifdef __cplusplus
}
#endif
#endif
