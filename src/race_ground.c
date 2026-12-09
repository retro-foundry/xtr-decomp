#include "race_ground.h"

static int signed_word(uint16_t word)
{
    return word & 0x8000u ? (int)word - 0x10000 : word;
}

static uint16_t absolute_speed(uint16_t speed)
{
    return speed & 0x8000u ? (uint16_t)(0u - speed) : speed;
}

static void launch_ramp(XtrGroundCar *car, uint16_t height, uint16_t jump, uint16_t flags)
{
    car->mode = 12;
    car->height = height;
    car->vertical_state = ((uint32_t)jump << 16) | flags;
}

static void hint_for_surface(XtrGroundCar *car, uint16_t field, uint16_t mask,
                             uint16_t on, uint16_t off)
{
    if (signed_word(absolute_speed(car->speed)) > 640) {
        if (car->mode == 12) return; /* An airborne car keeps its existing hint. */
        if (field & mask) {
            car->motion_hint = on;
            return;
        }
    }
    car->motion_hint = off;
}

static void stop_on_hazard(XtrGroundCar *car, uint8_t cue)
{
    car->sound_stop |= 1;
    car->motion_hint = car->speed = car->residual = car->slip = 0;
    car->cue = cue;
}

/* The dispatch indices come from the original table at $9170ba.
 * Pickups (3) are handled separately because they mutate the course grid. */
XtrGroundResult xtr_ground_effect(XtrGroundCar *car, uint16_t surface, uint16_t field_mask)
{
    switch (surface) {
    case 0:
        break;
    case 1:
        if (car->inherited_surface != 1) {
            car->cue = 17;
            car->speed = car->speed & 0x8000u ? UINT16_C(0xec00) : UINT16_C(0x1400);
        }
        break;
    case 2:
    case 12:
        if (car->inherited_surface != surface)
            launch_ramp(car, 0, surface == 2 ? 600 : 660, 0);
        break;
    case 4:
        if (car->inherited_surface != 4 && car->mode != 11) {
            unsigned excess = (uint16_t)(absolute_speed(car->speed) - 960u);
            if (!(excess & 0x8000u)) {
                excess >>= 3;
                launch_ramp(car, 256, (uint16_t)(excess > 300 ? 300 : excess), UINT16_MAX);
            }
        }
        break;
    case 5:
        hint_for_surface(car, field_mask, 1, 2, 0);
        break;
    case 6:
        car->motion_hint = 0;
        break;
    case 7:
        hint_for_surface(car, field_mask, 4, 2, 0);
        break;
    case 8:
        if (car->inherited_surface != 8)
            car->cue = 21;
        hint_for_surface(car, field_mask, 4, UINT16_MAX, UINT16_C(0xfffe));
        break;
    case 9:
        stop_on_hazard(car, 29);
        car->mode = 23;
        return XTR_GROUND_STOPPED;
    case 10:
    case 13:
    case 14:
        stop_on_hazard(car, surface == 10 ? 21 : surface == 13 ? 23 : 22);
        car->mode = 22;
        car->height = 0;
        /* These modes repurpose the vertical word pair as a script link. */
        car->vertical_state = surface == 10 ? 0x9099e2u : surface == 13 ? 0x908bc2u : 0x9092d2u;
        car->animation_tag = (uint16_t)(surface == 10 ? -3 : surface == 13 ? -2 : -13);
        return XTR_GROUND_STOPPED;
    case 11:
        if (car->steering != 0) {
            car->travel -= (uint32_t)(signed_word(car->steering) * 64);
            if (car->travel & UINT32_C(0x80000000))
                car->travel += UINT32_C(0xb4000);
            else if (car->travel >= UINT32_C(0xb4000))
                car->travel -= UINT32_C(0xb4000);
        }
        break;
    default:
        return XTR_GROUND_UNLIFTED;
    }
    return XTR_GROUND_MOVING;
}
