#include "race_driver_input.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint8_t controls[8];
    unsigned count;
} Slots;

static void write_slot(void *context, uint16_t slot, uint8_t controls)
{
    Slots *slots = context;
    if (slot >= sizeof slots->controls) abort();
    slots->controls[slot] = controls;
    ++slots->count;
}

static void expect(bool equal, const char *name)
{
    if (!equal) {
        fprintf(stderr, "driver input case %s differs\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    XtrDriverInputs input = {
        .car_count = 5, .local_count = 2, .link_first_count = 1, .link_second_count = 2,
        .local_controls = UINT32_C(0x40302010), .link_controls = UINT32_C(0x11223344),
    };
    Slots seen = {0};
    XtrDriverSlots out = xtr_route_driver_inputs(&input, write_slot, &seen);
    expect(out.next_slot == 2 && out.cars_written == 2 && seen.count == 2 &&
           seen.controls[4] == 0x10 && seen.controls[3] == 0x20, "local only");

    input.link_active = true;
    input.link_remote_first = true;
    seen = (Slots){0};
    out = xtr_route_driver_inputs(&input, write_slot, &seen);
    expect(out.next_slot == 1 && out.cars_written == 3 && seen.count == 3 &&
           seen.controls[4] == 0x44 && seen.controls[3] == 0x10 && seen.controls[2] == 0x20,
           "remote first");

    input.link_remote_first = false;
    seen = (Slots){0};
    out = xtr_route_driver_inputs(&input, write_slot, &seen);
    expect(out.next_slot == 0 && out.cars_written == 4 && seen.count == 4 &&
           seen.controls[4] == 0x10 && seen.controls[3] == 0x20 &&
           seen.controls[2] == 0x44 && seen.controls[1] == 0x33, "remote second");

    input.car_count = input.local_count;
    seen = (Slots){0};
    out = xtr_route_driver_inputs(&input, write_slot, &seen);
    expect(out.next_slot == UINT16_MAX && out.cars_written == 2 && seen.count == 2,
           "no free slots for remote or AI");

    uint16_t timer = 1;
    expect(!xtr_ai_update_due(&timer) && timer == 0, "skip alternate AI field");
    expect(xtr_ai_update_due(&timer) && timer == 1, "run alternate AI field");
    expect(xtr_reverse_driver_steering(0x95) == 0x19 &&
           xtr_reverse_driver_steering(0x6a) == 0x26 &&
           xtr_reverse_driver_steering(0xff) == 0x3f, "reverse steering bits");
    expect(!xtr_steering_effect_expired(1, &timer) && timer == 0, "active steering effect");
    expect(xtr_steering_effect_expired(1, &timer) && timer == UINT16_MAX, "timed expiration");
    timer = 5;
    expect(xtr_steering_effect_expired(0, &timer) && timer == 5, "solo expiration");
    return EXIT_SUCCESS;
}
