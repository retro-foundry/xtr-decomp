#ifndef XTR_RACE_LIVE_H
#define XTR_RACE_LIVE_H

#include "control_editor.h"
#include "frontend_services.h"
#include "race_dispatch.h"
#include "race_loop.h"
#include "race_music.h"
#include "race_program.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    XtrRaceDispatch gameplay;
    XtrRaceProgram program;
    XtrRaceLoop loop;
    XtrFrontServices *services;
    XtrMusic *music;
    const XtrInputFrame *input;
    const uint8_t *stock_controls;
    /* Report a failure without returning. The host owns the fatal diagnostics. */
    void (*program_fault)(void *, XtrRaceProgramFault);
    void (*service_fault)(void *, const XtrFrontServiceFault *);
    uint16_t joystick;
    bool fire;
} XtrRaceLive;

void xtr_race_live_bind(XtrRaceLive *);
bool xtr_race_live_step(XtrRaceLive *);
void xtr_race_live_stage(XtrRaceLive *, XtrRaceFieldStage);
void xtr_race_live_input(XtrRaceLive *, uint8_t controls, bool fire, const uint8_t *keys);
void xtr_race_live_advance(XtrRaceLive *, uint8_t controls);

#ifdef __cplusplus
}
#endif
#endif
