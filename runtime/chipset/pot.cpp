// Ordinary Amiga pot ports: inputdevice.c cap_check, charge_cap and POTGO.
#include "amiga_recomp/chipset.hpp"
#include <algorithm>

namespace arecomp {
bool Chipset::import_pot_input(const PotInputState& state) {
    if (now_ || frames_ || (state.latch & ~0xff00u)) return false;
    for (const auto& port : state.ports)
        for (const auto& axis : port.axes)
            if (axis.capacitor > 511 || axis.target > 511 || axis.phase > 2) return false;
    pot_input_ = state;
    regs_[reg::POTGO >> 1] = state.latch;
    return true;
}

void Chipset::write_potgo(u16 value) {
    // Original inputdevice.c POTGO: input data latches retain their prior value.
    pot_input_.latch = static_cast<u16>((pot_input_.latch & 0x5500) | (value & 0xaa00));
    for (unsigned i = 0; i < 8; i += 2) {
        const u16 direction = static_cast<u16>(0x200u << i);
        const u16 data = static_cast<u16>(0x100u << i);
        if (value & direction)
            pot_input_.latch = static_cast<u16>((pot_input_.latch & ~data) | (value & data));
    }
    regs_[reg::POTGO >> 1] = pot_input_.latch;
    if (value & 1)
        for (auto& port : pot_input_.ports)
            for (auto& axis : port.axes) { axis.phase = 1; axis.counter = 0; }
}

void Chipset::step_pot_inputs(bool hsync) {
    // inputdevice.c cap_check/charge_cap, __LIBRETRO__ ordinary-port profile.
    for (unsigned port_index = 0; port_index < 2; ++port_index) {
        auto& port = pot_input_.ports[port_index];
        for (unsigned i = 0; i < 2; ++i) {
            auto& axis = port.axes[i];
            const unsigned shift = port_index * 4 + i * 2;
            const bool output = (pot_input_.latch & (0x200u << shift)) != 0;
            const bool high = (pot_input_.latch & (0x100u << shift)) != 0;
            int charge = axis.analog && axis.capacitor < axis.target ? 1 : 0;
            if ((port.gamepad_pullup && axis.digital) || (pot_input_.mouse_pullup && port.mouse)) charge = 1;
            bool can_charge = true;
            if (!output) {
                if (axis.phase && hsync) ++axis.counter;
                if (axis.phase == 1) {
                    if (axis.counter < (config_.standard == VideoStandard::Ntsc ? 7 : 8)) {
                        charge = -2; can_charge = hsync;
                    } else { axis.phase = 2; axis.counter = 0; }
                }
                if (axis.analog && axis.phase == 2 && axis.capacitor >= axis.target) axis.phase = 0;
                if ((axis.digital || port.mouse) && axis.phase == 2 && axis.capacitor >= 10 && !axis.pressed) axis.phase = 0;
                if (i == 1 && charge == 0) charge = 2; // libretro P9 pullup
            } else {
                charge = high ? 2 : -2;
                if (high) axis.phase = 0;
                if (axis.pressed) ++axis.counter;
            }
            if (axis.pressed) charge = -2;
            if (charge == 0 && ((pot_input_.mouse_pullup && port.mouse && axis.digital) ||
                                (port.gamepad_pullup && axis.digital))) charge = 2;
            if (can_charge) {
                if (charge < -1 || charge > 1) charge *= 80;
                axis.capacitor = static_cast<u16>(std::clamp(int(axis.capacitor) + charge, 0, 511));
            }
        }
    }
}

} // namespace arecomp
