#include "race_driver_input.h"

static void write_batch(XtrDriverSlots *slots, uint16_t count, uint32_t controls,
                         XtrWriteControl write, void *context)
{
    uint16_t remaining = (uint16_t)(count - 1u);
    do {
        write(context, slots->next_slot--, (uint8_t)controls);
        ++slots->cars_written;
        controls = (controls >> 8) | (controls << 24);
    } while (remaining--);
}

XtrDriverSlots xtr_route_driver_inputs(const XtrDriverInputs *input,
                                       XtrWriteControl write, void *context)
{
    XtrDriverSlots slots = {.next_slot = (uint16_t)(input->car_count - 1u)};
    if (input->link_active && input->link_remote_first)
        write_batch(&slots, input->link_first_count, input->link_controls, write, context);
    write_batch(&slots, input->local_count, input->local_controls, write, context);
    if (!(slots.next_slot & 0x8000u) && input->link_active && !input->link_remote_first)
        write_batch(&slots, input->link_second_count, input->link_controls, write, context);
    return slots;
}

bool xtr_ai_update_due(uint16_t *interval)
{
    if (!(--*interval & 0x8000u))
        return false;
    *interval = 1;
    return true;
}

uint8_t xtr_reverse_driver_steering(uint8_t controls)
{
    return (uint8_t)((controls & 0x33u) | ((controls & 4u) << 1) | ((controls & 8u) >> 1));
}

bool xtr_steering_effect_expired(uint16_t last_player, uint16_t *ticks)
{
    return last_player == 0 || (--*ticks & 0x8000u);
}
