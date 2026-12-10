#ifndef XTR_RACE_PROGRAM_H
#define XTR_RACE_PROGRAM_H

#include "game_images.h"
#include "race_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_RACE_RUNSEG_ENTER = 0x9fb2dc, XTR_RACE_RUNSEG_RETURN = 0x9fb3d4 };

typedef struct {
    XtrMenuMemory memory;
    XtrCallbackState *frame;
    const XtrRaceImage *image;
    XtrFrontHeap *heap;
    XtrNativeStorage *storage;
    XtrRaceAudio *audio;
    bool *racing, *awaiting_release;
    void (*load_sound)(void *);
    void (*step)(void *);
    void (*publish)(void *);
} XtrRaceProgram;

typedef struct {
    const char *reason;
    uint32_t address;
    bool out_of_memory;
} XtrRaceProgramFault;

XtrRaceProgramFault xtr_race_program_start(const XtrRaceProgram *);
XtrRaceProgramFault xtr_race_program_return(const XtrRaceProgram *);

#ifdef __cplusplus
}
#endif
#endif
