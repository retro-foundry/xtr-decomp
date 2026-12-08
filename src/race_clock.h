#ifndef XTR_RACE_CLOCK_H
#define XTR_RACE_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t fields;
    uint16_t field_in_second;
    uint16_t frames_this_second;
    uint16_t frames_last_second;
    uint16_t input_cooldown;
} XtrRaceClock;

void xtr_race_clock_tick(XtrRaceClock *clock);

typedef struct {
    int16_t phase;
    uint16_t ticks;
    uint32_t light_y;
    uint8_t extra_light_y;
} XtrCountdown;

typedef enum {
    XTR_COUNTDOWN_WAIT,
    XTR_COUNTDOWN_INSTALL_LIGHTS,
    XTR_COUNTDOWN_SHOW_SIGNAL,
    XTR_COUNTDOWN_HIDE_GREEN,
    XTR_COUNTDOWN_MOVE_LIGHTS,
    XTR_COUNTDOWN_RESTORE_LIGHTS,
    XTR_COUNTDOWN_DONE
} XtrCountdownAction;

typedef struct {
    XtrCountdownAction action;
    uint8_t signal;
    uint8_t cue;
} XtrCountdownUpdate;

XtrCountdownUpdate xtr_countdown_tick(XtrCountdown *countdown);

#ifdef __cplusplus
}
#endif

#endif
