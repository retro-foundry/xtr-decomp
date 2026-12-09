#pragma once

#include "amiga_recomp/guest_memory.hpp"
#include "race_pause.h"

namespace xtr::pause {
using arecomp::u32;
inline constexpr u32 page = XTR_PAUSE_PAGE, text = XTR_PAUSE_TEXT, row = XTR_PAUSE_ROW;
inline constexpr u32 lap_times = XTR_PAUSE_LAP_TIMES, race_type = XTR_PAUSE_RACE_TYPE;
}
