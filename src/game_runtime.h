#ifndef XTR_GAME_RUNTIME_H
#define XTR_GAME_RUNTIME_H

#include "frontend_field.h"
#include "frontend_live.h"
#include "race_live.h"
#include "race_present.h"

#include <setjmp.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_GAME_OK, XTR_GAME_FAULT, XTR_GAME_READ_FAULT, XTR_GAME_WRITE_FAULT, XTR_GAME_HOST_ERROR, XTR_GAME_NO_MEMORY,
} XtrGameErrorKind;

typedef struct {
    XtrGameErrorKind kind;
    uint32_t address;
    char detail[640];
} XtrGameError;

typedef struct {
    const char *program, *race, *assets, *packed, *art, *save;
} XtrGamePaths;

enum {
    XTR_GAME_TRACE_CONTACTS = 1, XTR_GAME_TRACE_AI = 2,
    XTR_GAME_TRACE_RENDER = 4, XTR_GAME_TRACE_STANDINGS = 8,
    XTR_GAME_COURSE_NAME_BYTES = 33,
};

/* Runtime ownership is C. The replay tools also read the same state for
 * their diagnostic captures, without owning or replacing game services. */
typedef struct {
    XtrNativeStorage storage;
    XtrFrontServices services;
    XtrCallbackState frame;
    XtrFrontendLive front;
    XtrRaceLive race;
    XtrFrontendField field;
    XtrFrontendArt *art;
    XtrRaceImage image;
    XtrRaceRenderer renderer;
    XtrRaceAudio audio;
    XtrMusic music;
    XtrRaceArt race_art;
    XtrInputFrame input;
    uint8_t stock_controls[XTR_CONTROL_MAP_BYTES];
    bool have_stock_controls;
    XtrControlEditor editor;
    uint32_t palette[256];
    uint8_t indices[XTR_CHUNKY_PIXELS];
    size_t indexed_bytes;
    unsigned race_frames;
    bool racing, awaiting_release, awaiting_confirm_release, race_art_loaded;
    char *assets, *packed, *art_path, *save;
    XtrRaceContactTrace contact_trace;
    XtrRaceDriverStats driver_trace;
    XtrRaceProgressStats progress_trace;
    XtrCompetitionTrace competition_trace;
    unsigned race_exports, deferred_drivers, trace;
    uint32_t last_entry;
    unsigned step_depth;
    XtrGameError error;
    jmp_buf unwind;
} XtrGame;

XtrGame *xtr_game_open(const XtrGamePaths *, uint32_t entropy_seed, unsigned trace, XtrGameError *);
void xtr_game_close(XtrGame *);
bool xtr_game_tick(XtrGame *, const XtrInputFrame *);
bool xtr_game_compose(XtrGame *, uint32_t screen[XTR_CHUNKY_PIXELS]);
unsigned xtr_game_frame_width(const XtrGame *);
unsigned xtr_game_frame_height(const XtrGame *);
bool xtr_game_compose_frame(XtrGame *, uint32_t *screen, size_t capacity);
bool xtr_game_compose_pitched(XtrGame *, uint32_t *screen, unsigned pitch, size_t capacity);
bool xtr_game_compose_format(XtrGame *, uint32_t *screen, unsigned pitch, size_t capacity, XtrPixelFormat);
#ifdef __amigaos__
typedef enum { XTR_RTG_INDEXED, XTR_RTG_DRAWN, XTR_RTG_ERROR } XtrRtgResult;
XtrRtgResult xtr_game_present_rgb(XtrGame *, uint32_t *screen, unsigned pitch, size_t capacity,
                                  uint8_t *scratch, size_t scratch_bytes, XtrPixelFormat, uint32_t *retained_sky);
#endif
bool xtr_game_prepare_motion(XtrGame *, unsigned fraction);
bool xtr_game_shutdown(XtrGame *);
bool xtr_game_paused(const XtrGame *);
bool xtr_game_exited(const XtrGame *);
void xtr_game_mix_effects(XtrGame *, int16_t out[XTR_RACE_PCM_SAMPLES]);
void xtr_game_mix_music(XtrGame *, int16_t out[XTR_RACE_PCM_SAMPLES]);
void xtr_game_course_name(const XtrGame *, char out[XTR_GAME_COURSE_NAME_BYTES]);
void xtr_game_save_crash(const XtrGame *, const char *reason, bool has_address, uint32_t address);

#ifdef __cplusplus
}
#endif
#endif
