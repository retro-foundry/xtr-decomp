#ifndef XTR_RACE_DRIVER_INPUT_H
#define XTR_RACE_DRIVER_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*XtrWriteControl)(void *context, uint16_t slot, uint8_t controls);

typedef struct {
    uint16_t car_count, local_count, link_first_count, link_second_count;
    uint32_t local_controls, link_controls;
    bool link_active, link_remote_first;
} XtrDriverInputs;

typedef struct {
    uint16_t next_slot;
    uint32_t cars_written;
} XtrDriverSlots;

/* The rightmost byte is the first device. Car records advance while the
 * corresponding controller bytes are laid out backwards. */
XtrDriverSlots xtr_route_driver_inputs(const XtrDriverInputs *input,
                                       XtrWriteControl write, void *context);
bool xtr_ai_update_due(uint16_t *interval);
uint8_t xtr_reverse_driver_steering(uint8_t controls);
bool xtr_steering_effect_expired(uint16_t last_player, uint16_t *ticks);

#ifdef __cplusplus
}
#endif

#endif
