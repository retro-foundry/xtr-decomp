#pragma once

#include "native_callback.hpp"
#include "race_pause.h"

namespace xtr::pause {
using abi::u32;
inline constexpr u32 page = XTR_PAUSE_PAGE, text = XTR_PAUSE_TEXT, row = XTR_PAUSE_ROW;
inline constexpr u32 lap_times = XTR_PAUSE_LAP_TIMES, race_type = XTR_PAUSE_RACE_TYPE;
}
