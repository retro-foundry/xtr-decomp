#pragma once

#include "amiga_recomp/guest_memory.hpp"

namespace xtr::pause {
using arecomp::u32;
inline constexpr u32 page = 0x90d708, text = 0x90d70a, row = 0x90cee6;
inline constexpr u32 left = 0x912ba8, right = 0x912bac, fire = 0x912bb0;
inline constexpr u32 previous_page = 0x912816, next_page = 0x9128b2;
inline constexpr u32 resume = 0x911f52, exit = 0x911fb6;
inline constexpr u32 lap_times = 0x8e143c, lap_time_action = 0x91248e;
inline constexpr u32 race_type = 0x8e1540;

inline bool available(u32 action) {
    switch (action) {
    case previous_page:
    case next_page:
    case resume:
    case exit:
    case 0x911e86: // Panorama
    case 0x911ed4: case 0x911f02: case 0x911f2e: // Frame cap
    case 0x9120e2: case 0x912118: case 0x91214e: // Camera height
    case 0x9121ac: case 0x9121ec: case 0x912232: // Horizon
    case lap_time_action: case 0x9124de: // Lap times and dust
        return true;
    default:
        return false;
    }
}
}
