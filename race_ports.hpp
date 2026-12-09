#pragma once

#include "amiga_recomp/runtime.hpp"
#include "chunky.hpp"

namespace xtr {
struct RaceInput {
    arecomp::u16 joystick{};
    bool fire{};

    void set(bool left, bool right, bool up, bool down, bool trigger) noexcept {
        joystick = (left ? 0x200 : 0) | (right ? 2 : 0) |
                   (left != up ? 0x100 : 0) | (right != down ? 1 : 0);
        fire = trigger;
    }
};

inline bool race_port(arecomp::Runtime& rt, arecomp::M68kState& cpu,
                      Palette& palette, const RaceInput& input, bool sound = false) {
    using namespace arecomp;
    switch (cpu.pc) {
    case 0x91dc80:
    case 0x91dcc8: {
        // The seeded diagnostic still runs the original rotation loop.
        // The live port animates packed RGB directly.
        const u16 offset = static_cast<u16>(cpu.d[6]);
        if (offset < 0x180 || offset >= 0x1c0 || (offset & 1))
            throw FatalError{"invalid XTR palette animation entry", cpu.pc};
        const auto source = 4 * static_cast<std::int16_t>(cpu.d[1]);
        const u16 hi = rt.read16(cpu.a[0] + source);
        const u16 lo = rt.read16(cpu.a[1] + source);
        palette[224 + (offset - 0x180) / 2] =
            (u32(hi & 0xf00) << 12) | (u32(lo & 0xf00) << 8) |
            (u32(hi & 0xf0) << 8) | (u32(lo & 0xf0) << 4) |
            (u32(hi & 0xf) << 4) | u32(lo & 0xf);
        cpu.pc += 16;
        return true;
    }
    case 0x91cfba: cpu.pc = 0x91cfc0; return true;
    case 0x91d09c: cpu.pc = 0x91d0a2; return true;
    case 0x911ac6:
        cpu.d[1] = (cpu.d[1] & 0xffff0000) | input.joystick;
        cpu.pc = 0x911aca;
        return true;
    case 0x911b06: // Second joystick is not connected in the one-player route.
        cpu.d[1] &= 0xffff0000;
        cpu.pc = 0x911b0a;
        return true;
    case 0x911b46: // CIA bit 6 is the unused $dff00a joystick's Fire.
        cpu.z = 0;
        cpu.pc = 0x911b4e;
        return true;
    case 0x911c3e: // CIA bit 7 goes with the $dff00c directions above.
        cpu.z = input.fire;
        cpu.pc = 0x911c46;
        return true;
    case 0x91d42e: // The seeded diagnostic still has no audio output.
        if (sound) return false;
        cpu.pc = 0x91d434;
        return true;
    default:
        return false;
    }
}
}
