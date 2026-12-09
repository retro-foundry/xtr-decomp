#pragma once

#include "native_callback.hpp"

/* Only the oracle knows about the original machine. The C callback receives
 * just the packed state used by the SDL build. */
inline XtrCallbackState to_native_frame(const arecomp::M68kState& state) {
    XtrCallbackState frame{};
    for (unsigned i = 0; i < 8; ++i) {
        frame.d[i] = state.d[i];
        frame.a[i] = state.a[i];
    }
    frame.pc = state.pc;
    xtr_callback_set_flags(&frame, state.ccr());
    return frame;
}

inline void from_native_frame(arecomp::M68kState& state, const XtrCallbackState& frame) {
    for (unsigned i = 0; i < 8; ++i) {
        state.d[i] = frame.d[i];
        state.a[i] = frame.a[i];
    }
    state.pc = frame.pc;
    state.set_ccr(xtr_callback_flags(&frame));
}

template <class Run>
auto run_native_frame(arecomp::M68kState& state, Run run) {
    auto frame = to_native_frame(state);
    auto result = run(&frame);
    from_native_frame(state, frame);
    return result;
}
