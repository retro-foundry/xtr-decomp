#pragma once

#include "amiga_recomp/guest_memory.hpp"
#include "chunky.hpp"
#include "race_view_pose.h"
#include <algorithm>

namespace xtr {
// Addresses in the canonical Race placement used by both standalone targets.
inline constexpr arecomp::u32 race_publish = 0x91cd90;
inline constexpr arecomp::u32 race_field_wait = 0x91cc2c;

struct SplitViewLayout {
    unsigned count, columns, rows, panel_width, panel_height, left, top;
};

inline unsigned race_view_count(const arecomp::GuestMemory& ram) {
    return ram.peek16(0x8e141c) + unsigned(ram.peek16(0x8e1ecc) != 0);
}

inline SplitViewLayout split_view_layout(const arecomp::GuestMemory& ram) {
    const auto count = race_view_count(ram);
    const unsigned columns = ram.peek16(0x8e1428), rows = ram.peek16(0x8e142a);
    if (!count || count > 4 || columns < 64 || columns > width || (columns & 15) || !rows || rows > screen_height)
        throw arecomp::FatalError{"invalid XTR viewport layout", race_publish};
    const auto panel_width = columns * (columns <= width / 2 ? 2u : 1u);
    const auto panel_height = std::min(rows * (ram.peek16(0x8e1432) ? 1u : 2u), screen_height / count);
    return {count, columns, rows, panel_width, panel_height,
            (width - panel_width) / 2, (screen_height - panel_height * count) / 2};
}

inline void read_split_road(const arecomp::GuestMemory& ram, std::span<std::uint8_t> target) {
    using arecomp::FatalError;
    const auto view = split_view_layout(ram);
    const auto first = ram.peek32(0x902344), stride = ram.peek32(0x8e1514);
    if (target.size() != width * screen_height || first < 0x200010 || first >= 0xa00000 ||
        stride != view.columns * view.rows || first + stride * view.count > 0xa00000)
        throw FatalError{"invalid XTR viewport buffer chain", first};
    std::fill(target.begin(), target.end(), 32);
    for (unsigned i = 0; i < view.count; ++i) {
        const auto address = first + stride * i;
        const auto dirty = ram.peek16(first - 4u * (i + 1u)) + 1u;
        const auto* pixels = ram.host_ptr(address);
        if (dirty > view.rows || !pixels || ram.host_ptr(address + stride - 1u) != pixels + stride - 1u)
            throw FatalError{"invalid XTR viewport extent", address};
        // Each view has its own dirty row count and its own byte-lane buffer.
        using arecomp::u16;
        const XtrIndexedViewport geometry{u16(view.columns), u16(view.rows), u16(dirty),
                                           u16(view.panel_width), u16(view.panel_height), width};
        auto* dest = target.data() + (view.top + i * view.panel_height) * width + view.left;
        if (!xtr_copy_indexed_viewport(geometry, dest, pixels))
            throw FatalError{"invalid XTR viewport copy", address};
    }
}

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
