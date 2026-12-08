#include "track_picker.h"

/* FrontEnd's control priority and 16-bit selection arithmetic at $8710ae.
 * The count is the original loaded catalogue count, not a UI constant. */
XtrTrackPickerAction xtr_track_picker_tick(XtrTrackPicker *picker)
{
    if (picker->cooldown)
        return XTR_PICKER_LOCKED;

    if (picker->primary & (1u << 10)) {
        picker->cooldown = 10;
        return XTR_PICKER_CANCEL;
    }
    if (picker->primary & (1u << 5))
        return XTR_PICKER_INFO;
    if (picker->primary & (1u << 4)) {
        picker->cooldown = 10;
        return XTR_PICKER_CONFIRM_PRIMARY;
    }

    const uint16_t last = (uint16_t)(picker->count - 1u);
    if (picker->primary & (1u << 2)) {
        picker->cooldown = 10;
        if (picker->selected) {
            --picker->selected;
            return XTR_PICKER_LEFT;
        }
        picker->selected = last;
        return XTR_PICKER_WRAP_LEFT;
    }
    if (picker->primary & (1u << 3)) {
        picker->cooldown = 10;
        /* Flip the sign bit to compare the original signed words in C
         * without an implementation-defined unsigned-to-signed cast. */
        if ((last ^ 0x8000u) > (picker->selected ^ 0x8000u)) {
            ++picker->selected;
            return XTR_PICKER_RIGHT;
        }
        picker->selected = 0;
        return XTR_PICKER_WRAP_RIGHT;
    }
    if (picker->secondary & (1u << 4)) {
        picker->cooldown = 10;
        return XTR_PICKER_CONFIRM_SECONDARY;
    }
    return XTR_PICKER_NONE;
}
