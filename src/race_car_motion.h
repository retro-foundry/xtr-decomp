#ifndef XTR_RACE_CAR_MOTION_H
#define XTR_RACE_CAR_MOTION_H

#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_CAR_TRACTION, XTR_CAR_LAUNCH_BOOST, XTR_CAR_SPIN, XTR_CAR_AIRBORNE,
    XTR_CAR_RETURN_FALL, XTR_CAR_RECOVERY_DELAY, XTR_CAR_RECOVERY_WAIT,
    XTR_CAR_RETURN_TRAVEL, XTR_CAR_HAZARD_EFFECT, XTR_CAR_RETURN_RISE, XTR_CAR_INVALID_PHASE,
} XtrCarMotionPhase;

typedef struct {
    uint32_t x, z;
    uint16_t mode;
    XtrCarMotionPhase phase;
} XtrCarMotionEntry;

typedef enum {
    XTR_FLIGHT_TRACTION, XTR_FLIGHT_GLIDE, XTR_FLIGHT_BOUNCE, XTR_FLIGHT_LANDED, XTR_FLIGHT_SETTLED,
} XtrFlightStep;

typedef struct {
    XtrFlightStep step;
    uint16_t height, speed, heading, landing_phase;
    bool extend;
} XtrCarFlight;

XtrCarMotionEntry xtr_begin_car_motion(XtrEffectMemory memory, uint32_t car, uint16_t steering_offset);
XtrCarFlight xtr_tick_car_flight(XtrEffectMemory memory, uint32_t car, bool resume_bounce);
uint32_t xtr_tick_car_spin(XtrEffectMemory memory, uint32_t car);
void xtr_clear_car_mode(XtrEffectMemory memory, uint32_t car);
uint16_t xtr_car_contact_window(XtrEffectMemory memory, uint32_t car);

typedef enum {
    XTR_DRIVE_NEUTRAL, XTR_DRIVE_FORWARD, XTR_DRIVE_REVERSE, XTR_DRIVE_LEFT, XTR_DRIVE_LEFT_FORWARD,
    XTR_DRIVE_LEFT_REVERSE, XTR_DRIVE_RIGHT, XTR_DRIVE_RIGHT_FORWARD, XTR_DRIVE_RIGHT_REVERSE,
    XTR_DRIVE_FORCED,
} XtrDriveCommand;

typedef struct {
    uint16_t finish_request, drivers;
} XtrCarFrame;

typedef struct {
    XtrDriveCommand command;
    uint16_t mode, clearance;
    uint8_t controls;
    bool suppress_controls;
} XtrCarDriverStep;

typedef struct {
    uint16_t lap, finished, clock;
} XtrCarLapClock;

bool xtr_begin_car_frame(XtrEffectMemory memory, XtrCarFrame *frame);
bool xtr_prepare_car_driver(XtrEffectMemory memory, uint32_t car, uint16_t remaining, XtrCarDriverStep *step);
XtrCarLapClock xtr_tick_car_lap_clock(XtrEffectMemory memory, uint32_t car);

#ifdef __cplusplus
}
#endif
#endif
