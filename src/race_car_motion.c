#include "race_car_motion.h"

enum {
    CAR_MODE = 4, CAR_HEIGHT = 6, CAR_LIFT_SPEED = 8, CAR_LANDING_PHASE = 0xa,
    CAR_BODY_HEADING = 0x5c, CAR_TRAVEL_HEADING = 0x5a, CAR_SPEED = 0x64,
    CAR_X = 0x6c, CAR_Z = 0x70, CAR_CLEARANCE = 0x78, CAR_CUE = 0xb4, CAR_CONTACT_WINDOW = 0xcc,
    STEERING_OFFSET = 0x8e1508, ANGLE_TURN = 0xb4000, SPIN_DRAG = 0x200,
    RACE_FIELD = 0x8e14b6, DRIVER_COUNT = 0x8e1422, FRAME_FINISH_REQUEST = 0x8e1506,
    DRIVER_CONTROLS = 0x912c1e, COASTING = 0x8e150c, OTHER_NOTICE = 0x90fa10, MAX_CARS = 8,
    CAR_LAP = 0xa2, CAR_FINISHED = 0xb2, CAR_LAP_CLOCK = 0x9a,
};

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set_long(uint8_t *p, uint32_t value)
{
    set_word(p, (uint16_t)(value >> 16));
    set_word(p + 2, (uint16_t)value);
}

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static XtrCarMotionPhase motion_phase(uint16_t mode)
{
    /* Modes 0–9 share the loading of tyre and surface inputs. The
     * remaining entries match the authored phase table at $91705a. */
    if (mode < 10) return XTR_CAR_TRACTION;
    switch (mode) {
    case 10: return XTR_CAR_LAUNCH_BOOST;
    case 11: return XTR_CAR_SPIN;
    case 12: return XTR_CAR_AIRBORNE;
    case 18: return XTR_CAR_RETURN_FALL;
    case 19: return XTR_CAR_RECOVERY_DELAY;
    case 20: return XTR_CAR_RECOVERY_WAIT;
    case 21: return XTR_CAR_RETURN_TRAVEL;
    case 22: return XTR_CAR_HAZARD_EFFECT;
    case 23: return XTR_CAR_RETURN_RISE;
    default: return XTR_CAR_INVALID_PHASE;
    }
}

XtrCarMotionEntry xtr_begin_car_motion(XtrEffectMemory memory, uint32_t driver, uint16_t steering_offset)
{
    const uint8_t *car = span(memory, driver, CAR_Z + 4);
    set_word(span(memory, STEERING_OFFSET, 2), steering_offset);
    const uint16_t mode = word(car + CAR_MODE);
    return (XtrCarMotionEntry){longword(car + CAR_X), longword(car + CAR_Z), mode, motion_phase(mode)};
}

XtrCarFlight xtr_tick_car_flight(XtrEffectMemory memory, uint32_t driver, bool resume_bounce)
{
    uint8_t *car = span(memory, driver, CAR_CUE + 1);
    const uint16_t velocity = word(car + CAR_LIFT_SPEED);
    XtrCarFlight flight = {.speed = word(car + CAR_SPEED), .heading = word(car + CAR_TRAVEL_HEADING)};
    if (!resume_bounce) {
        const uint32_t next = (uint32_t)word(car + CAR_HEIGHT) + velocity;
        flight.height = (uint16_t)next;
        if (!(flight.height & 0x8000u)) {
            set_word(car + CAR_HEIGHT, flight.height);
            flight.height >>= 7;
            set_word(car + CAR_CLEARANCE, flight.height);
            set_word(car + CAR_LIFT_SPEED, (uint16_t)(velocity - 37u));
            /* Gravity is an addition of the wrapped negative word. */
            flight.extend = velocity >= 37;
            flight.step = flight.height <= 3 ? XTR_FLIGHT_TRACTION : XTR_FLIGHT_GLIDE;
            return flight;
        }
        flight.landing_phase = word(car + CAR_LANDING_PHASE);
        if (flight.landing_phase & 0x8000u) {
            flight.step = XTR_FLIGHT_LANDED;
            flight.extend = next > UINT16_MAX;
            return flight;
        }
    }

    /* At the first landing the car rebounds at half vertical speed,
     * capped at 250. The second landing has no bounce. */
    const uint16_t rebound = (uint16_t)(0u - velocity) >> 1;
    flight.extend = (velocity & 1u) != 0;
    if (!rebound) {
        flight.step = XTR_FLIGHT_SETTLED;
        return flight;
    }
    set_word(car + CAR_LIFT_SPEED, rebound > 250 ? 250 : rebound);
    set_word(car + CAR_HEIGHT, 0);
    set_word(car + CAR_CLEARANCE, 0);
    set_word(car + CAR_LANDING_PHASE, UINT16_MAX);
    car[CAR_CUE] = 5;
    flight.step = XTR_FLIGHT_BOUNCE;
    return flight;
}

uint32_t xtr_tick_car_spin(XtrEffectMemory memory, uint32_t driver)
{
    uint8_t *car = span(memory, driver, CAR_BODY_HEADING + 4);
    const uint32_t speed = longword(car + CAR_HEIGHT);
    const uint32_t before = longword(car + CAR_BODY_HEADING);
    uint32_t heading;
    if (word(car + CAR_LANDING_PHASE) & 0x8000u) {
        heading = before - speed;
        if (heading & 0x80000000u) heading += ANGLE_TURN;
    } else {
        heading = before + speed;
        if (!(heading & 0x80000000u) && heading >= ANGLE_TURN) heading -= ANGLE_TURN;
    }
    set_long(car + CAR_BODY_HEADING, heading);
    set_long(car + CAR_HEIGHT, speed - SPIN_DRAG);
    return speed;
}

void xtr_clear_car_mode(XtrEffectMemory memory, uint32_t driver)
{
    set_word(span(memory, driver + CAR_MODE, 2), 0);
}

uint16_t xtr_car_contact_window(XtrEffectMemory memory, uint32_t driver)
{
    return word(span(memory, driver + CAR_CONTACT_WINDOW, 2));
}

bool xtr_begin_car_frame(XtrEffectMemory memory, XtrCarFrame *frame)
{
    *frame = (XtrCarFrame){.finish_request = word(span(memory, FRAME_FINISH_REQUEST, 2))};
    if (frame->finish_request == 1) return true;
    frame->drivers = word(span(memory, DRIVER_COUNT, 2));
    if (!frame->drivers || frame->drivers > MAX_CARS) return false;

    uint8_t *field = span(memory, RACE_FIELD, 4);
    set_long(field, longword(field) + 1u);
    return true;
}

bool xtr_prepare_car_driver(XtrEffectMemory memory, uint32_t driver, uint16_t remaining, XtrCarDriverStep *step)
{
    /* The car roster follows increasing addresses, while the existing
     * control buffer is consumed in descending order. */
    static const XtrDriveCommand inputs[16] = {
        XTR_DRIVE_NEUTRAL, XTR_DRIVE_FORWARD, XTR_DRIVE_REVERSE, XTR_DRIVE_REVERSE,
        XTR_DRIVE_LEFT, XTR_DRIVE_LEFT_FORWARD, XTR_DRIVE_LEFT_REVERSE, XTR_DRIVE_LEFT_REVERSE,
        XTR_DRIVE_RIGHT, XTR_DRIVE_RIGHT_FORWARD, XTR_DRIVE_RIGHT_REVERSE, XTR_DRIVE_RIGHT_REVERSE,
        XTR_DRIVE_NEUTRAL, XTR_DRIVE_FORWARD, XTR_DRIVE_REVERSE, XTR_DRIVE_REVERSE,
    };
    if (remaining >= MAX_CARS) return false;
    const uint8_t *car = span(memory, driver, CAR_FINISHED + 2);
    const uint16_t mode = word(car + CAR_MODE), clearance = word(car + CAR_CLEARANCE);
    const bool finished = (word(car + CAR_FINISHED) & 0x8000u) != 0;
    const uint8_t controls = *span(memory, DRIVER_CONTROLS + remaining, 1);
    if (finished && (controls & 0x10u) && (word(span(memory, OTHER_NOTICE, 2)) & 0x8000u))
        set_word(span(memory, FRAME_FINISH_REQUEST, 2), 1);

    set_long(span(memory, COASTING, 4), UINT32_MAX);
    set_word(span(memory, STEERING_OFFSET, 2), 0);
    const bool forced = !(mode & 0x8000u) &&
                        (mode > 12 || (mode == 12 && !(clearance & 0x8000u) && clearance > 3));
    *step = (XtrCarDriverStep){.command = forced ? XTR_DRIVE_FORCED : inputs[finished ? 0 : controls & 15u],
        .mode = mode, .clearance = clearance, .controls = finished ? 0 : controls, .suppress_controls = finished};
    return true;
}

XtrCarLapClock xtr_tick_car_lap_clock(XtrEffectMemory memory, uint32_t driver)
{
    uint8_t *car = span(memory, driver, CAR_FINISHED + 2);
    const XtrCarLapClock lap = {word(car + CAR_LAP), word(car + CAR_FINISHED), word(car + CAR_LAP_CLOCK)};
    if (lap.lap && !lap.finished) {
        const uint16_t next = (uint16_t)(lap.clock + 2u);
        set_word(car + CAR_LAP_CLOCK, next & 0x8000u ? 0xfffc : next);
    }
    return lap;
}
