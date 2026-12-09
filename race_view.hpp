#pragma once

#include "amiga_recomp/guest_memory.hpp"
#include "chunky.hpp"

namespace xtr {
// Addresses in the canonical Race placement used by both standalone targets.
inline constexpr arecomp::u32 race_publish = 0x91cd90;
inline constexpr arecomp::u32 race_field_wait = 0x91cc2c;

inline std::span<const std::uint8_t> live_road_bytes(const arecomp::GuestMemory& ram) {
    using arecomp::FatalError;
    using arecomp::u32;
    if (ram.peek16(0x8e141c) != 1 || ram.peek16(0x8e1ecc) != 0 ||
        ram.peek16(0x8e1428) != width || ram.peek32(0x8e1440) != 0x91b8b2)
        throw FatalError{"unsupported XTR screen mode", race_publish};
    const u32 buffer = ram.peek32(0x902344);
    if (buffer < 0x200004 || buffer >= 0xa00000)
        throw FatalError{"XTR view buffer is outside race RAM", buffer};
    const auto height = ram.peek16(buffer - 4) + 1u;
    const auto full_height = ram.peek16(0x8e142a);
    if (height > screen_height || full_height < height)
        throw FatalError{"unexpected XTR race dimensions", buffer};
    const u32 start = buffer + (full_height - height) * width;
    const auto* pixels = ram.host_ptr(start);
    const auto size = width * height;
    if (start > 0xa00000 - size || !pixels)
        throw FatalError{"XTR chunky frame is outside race RAM", start};
    return {pixels, size};
}

inline IndexedRoad read_live_road(const arecomp::GuestMemory& ram) {
    const auto pixels = live_road_bytes(ram);
    if (pixels.size() != width * road_height)
        throw arecomp::FatalError{"unexpected seeded XTR viewport height", race_publish};
    return read_road(std::span<const std::uint8_t, width * road_height>(pixels.data(), pixels.size()));
}
}
