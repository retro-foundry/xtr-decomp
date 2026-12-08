#include "track_picker.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    const uint32_t left = 1u << 2, right = 1u << 3, fire = 1u << 4;
    const uint32_t info = 1u << 5, cancel = 1u << 10;
    XtrTrackPicker picker = {0, 104, 0, left | right, fire};
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_WRAP_LEFT);
    CHECK(picker.selected == 103 && picker.cooldown == 10);
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_LOCKED);
    picker.cooldown = 0;
    picker.primary = right;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_WRAP_RIGHT);
    CHECK(picker.selected == 0 && picker.cooldown == 10);
    picker.cooldown = 0;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_RIGHT);
    CHECK(picker.selected == 1 && picker.cooldown == 10);
    picker.cooldown = 0;
    picker.primary = left;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_LEFT);
    CHECK(picker.selected == 0 && picker.cooldown == 10);
    picker.cooldown = 0;
    picker.primary = cancel | info | fire | left;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_CANCEL);
    picker.cooldown = 0;
    picker.primary = info | fire | left;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_INFO && !picker.cooldown);
    picker.primary = fire | left;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_CONFIRM_PRIMARY);
    picker.cooldown = 0;
    picker.primary = 0;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_CONFIRM_SECONDARY);
    picker.cooldown = 0;
    picker.secondary = 0;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_NONE && !picker.cooldown);
    picker.count = 1;
    picker.primary = right;
    CHECK(xtr_track_picker_tick(&picker) == XTR_PICKER_WRAP_RIGHT && picker.selected == 0);
    return EXIT_SUCCESS;
}
