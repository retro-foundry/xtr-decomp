#pragma once

#include "native_storage.h"
#include "native_words.h"

#include <cstddef>
#include <cstdint>
#include <new>

#ifdef XTR_REFERENCE_CALLBACKS
#include "amiga_recomp/fragment_68020.hpp"
#endif

namespace xtr::abi {
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr u32 sign_extend_16(u16 v) noexcept {
    return v & 0x8000u ? 0xffff0000u | v : v;
}

#ifdef XTR_REFERENCE_CALLBACKS
// Original-execution probes keep their own machine state. The game and the
// probes share only the hand-written callback code and its arithmetic.
using CallbackFrame = arecomp::M68kState;
using HostStorage = arecomp::GuestMemory;
using CallbackIO = arecomp::Runtime;
using MemoryFault = arecomp::GuestFault;
using FatalError = arecomp::FatalError;
#else
// Arguments and continuations of the lifted callbacks. No CPU execution,
// exception vectors, cycle counters or chipset registers are modelled here.
struct CallbackFrame {
    u32 d[8]{}, a[8]{}, pc{};
    u8 x{}, n{}, z{}, v{}, c{};

    [[nodiscard]] u8 ccr() const noexcept {
        return (x ? XTR_FLAG_EXTEND : 0) | (n ? XTR_FLAG_NEGATIVE : 0) | (z ? XTR_FLAG_ZERO : 0) |
               (v ? XTR_FLAG_OVERFLOW : 0) | (c ? XTR_FLAG_CARRY : 0);
    }
    void set_ccr(u8 flags) noexcept {
        x = (flags & XTR_FLAG_EXTEND) != 0;
        n = (flags & XTR_FLAG_NEGATIVE) != 0;
        z = (flags & XTR_FLAG_ZERO) != 0;
        v = (flags & XTR_FLAG_OVERFLOW) != 0;
        c = (flags & XTR_FLAG_CARRY) != 0;
    }
};

struct MemoryFault { u32 address; bool read; };
struct FatalError { const char* reason; u32 address; };

class HostStorage {
public:
    static constexpr u32 kPageSize = XTR_DATA_PAGE, kPageMask = kPageSize - 1;

    HostStorage() {
        if (!xtr_storage_create(&storage_)) throw std::bad_alloc{};
    }
    ~HostStorage() { xtr_storage_destroy(&storage_); }
    HostStorage(const HostStorage&) = delete;
    HostStorage& operator=(const HostStorage&) = delete;

    [[nodiscard]] u8* span(u32 offset, u64 size) noexcept {
        return xtr_storage_write_span(&storage_, offset, size);
    }
    [[nodiscard]] const u8* span(u32 offset, u64 size) const noexcept {
        return xtr_storage_read_span(&storage_, offset, size);
    }
    [[nodiscard]] u8* host_ptr(u32 offset) noexcept { return span(offset, 1); }
    [[nodiscard]] const u8* host_ptr(u32 offset) const noexcept { return span(offset, 1); }
    [[nodiscard]] bool is_ram(u32 offset) const noexcept { return host_ptr(offset) != nullptr; }
    [[nodiscard]] static constexpr u32 address_mask() noexcept { return UINT32_MAX; }
    [[nodiscard]] XtrNativeStorage& native_data() noexcept { return storage_; }
    [[nodiscard]] const XtrNativeStorage& native_data() const noexcept { return storage_; }

    bool load(u32 offset, const u8* data, std::size_t bytes) noexcept {
        return xtr_storage_load(&storage_, offset, data, bytes);
    }
    [[nodiscard]] u8 peek8(u32 offset) const noexcept {
        const auto* data = host_ptr(offset);
        return data ? *data : 0xffu;
    }
    [[nodiscard]] u16 peek16(u32 offset) const noexcept {
        if (const auto* data = span(offset, 2)) return (u16(data[0]) << 8) | data[1];
        return (u16(peek8(offset)) << 8) | peek8(offset + 1);
    }
    [[nodiscard]] u32 peek32(u32 offset) const noexcept {
        if (const auto* data = span(offset, 4)) return longword(data);
        return (u32(peek16(offset)) << 16) | peek16(offset + 2);
    }

    [[nodiscard]] static constexpr u32 longword(const u8* data) noexcept {
        return (u32(data[0]) << 24) | (u32(data[1]) << 16) | (u32(data[2]) << 8) | data[3];
    }

private:
    XtrNativeStorage storage_{};
};

class CallbackIO {
public:
    explicit CallbackIO(HostStorage& storage) : storage_(storage) {}
    [[nodiscard]] HostStorage& memory() noexcept { return storage_; }
    [[nodiscard]] u8 read8(u32 offset) const {
        return *access(offset, 1, true);
    }
    [[nodiscard]] u16 read16(u32 offset) const {
        if (offset & 1) throw MemoryFault{offset, true};
        const auto* data = access(offset, 2, true);
        return (u16(data[0]) << 8) | data[1];
    }
    [[nodiscard]] u32 read32(u32 offset) const {
        if (offset & 1) throw MemoryFault{offset, true};
        if (const auto* data = storage_.span(offset, 4)) return HostStorage::longword(data);
        const u32 upper = read16(offset);
        return (upper << 16) | read16(offset + 2);
    }
    void write8(u32 offset, u8 value) { *access(offset, 1, false) = value; }
    void write16(u32 offset, u16 value) {
        if (offset & 1) throw MemoryFault{offset, false};
        auto* data = access(offset, 2, false);
        data[0] = u8(value >> 8);
        data[1] = u8(value);
    }
    void write32(u32 offset, u32 value) {
        if (offset & 1) throw MemoryFault{offset, false};
        if (auto* data = storage_.span(offset, 4)) {
            data[0] = u8(value >> 24);
            data[1] = u8(value >> 16);
            data[2] = u8(value >> 8);
            data[3] = u8(value);
        } else {
            write16(offset, u16(value >> 16));
            write16(offset + 2, u16(value));
        }
    }
    void push32(CallbackFrame& frame, u32 value) {
        frame.a[7] -= 4;
        write32(frame.a[7], value);
    }
    [[nodiscard]] u32 pop32(CallbackFrame& frame) const {
        const u32 value = read32(frame.a[7]);
        frame.a[7] += 4;
        return value;
    }

private:
    [[nodiscard]] u8* access(u32 offset, u32 size, bool read) const {
        if (auto* data = storage_.span(offset, size)) return data;
        throw MemoryFault{offset, read};
    }
    HostStorage& storage_;
};
#endif

// Packed fields such as an AI route flag and some callback return frames
// can start on an odd byte. No external device reads are part of these.
inline u16 read_data16(CallbackIO& io, u32 offset) {
    if (!(offset & 1)) return io.read16(offset);
    const u16 upper = io.read8(offset);
    return (upper << 8) | io.read8(offset + 1);
}
inline u32 read_data32(CallbackIO& io, u32 offset) {
    if (!(offset & 1)) return io.read32(offset);
    const u32 upper = io.read8(offset);
    const u32 middle = io.read16(offset + 1);
    return (upper << 24) | (middle << 8) | io.read8(offset + 3);
}
inline void write_data32(CallbackIO& io, u32 offset, u32 value) {
    if (!(offset & 1)) return io.write32(offset, value);
    io.write8(offset, u8(value >> 24));
    io.write16(offset + 1, u16(value >> 8));
    io.write8(offset + 3, u8(value));
}
inline void push_data32(CallbackIO& io, CallbackFrame& frame, u32 value) {
    frame.a[7] -= 4;
    write_data32(io, frame.a[7], value);
}
inline u32 pop_data32(CallbackIO& io, CallbackFrame& frame) {
    const u32 value = read_data32(io, frame.a[7]);
    frame.a[7] += 4;
    return value;
}

namespace sem {
template <unsigned W>
inline void logic_flags(CallbackFrame& frame, u32 value) noexcept {
    frame.set_ccr((frame.ccr() & XTR_FLAG_EXTEND) | xtr_word_test(value, W).flags);
}
template <unsigned W>
inline u32 add(CallbackFrame& frame, u32 left, u32 right) noexcept {
    const auto r = xtr_word_sum(left, right, W, false);
    frame.set_ccr(r.flags | ((r.flags & XTR_FLAG_CARRY) ? XTR_FLAG_EXTEND : 0));
    return r.value;
}
template <unsigned W>
inline u32 sub(CallbackFrame& frame, u32 left, u32 right) noexcept {
    const auto r = xtr_word_sum(left, right, W, true);
    frame.set_ccr(r.flags | ((r.flags & XTR_FLAG_CARRY) ? XTR_FLAG_EXTEND : 0));
    return r.value;
}
template <unsigned W>
inline void cmp(CallbackFrame& frame, u32 left, u32 right) noexcept {
    frame.set_ccr((frame.ccr() & XTR_FLAG_EXTEND) | xtr_word_sum(left, right, W, true).flags);
}
template <unsigned W>
inline u32 lsr(CallbackFrame& frame, u32 value, unsigned count) noexcept {
    const auto r = xtr_word_shift_right(value, count, W);
    const auto extend = count ? ((r.flags & XTR_FLAG_CARRY) ? XTR_FLAG_EXTEND : 0) : (frame.ccr() & XTR_FLAG_EXTEND);
    frame.set_ccr(r.flags | extend);
    return r.value;
}
inline void logic_flags8(CallbackFrame& frame, u32 v) noexcept { logic_flags<8>(frame, v); }
inline void logic_flags16(CallbackFrame& frame, u32 v) noexcept { logic_flags<16>(frame, v); }
inline void logic_flags32(CallbackFrame& frame, u32 v) noexcept { logic_flags<32>(frame, v); }
inline void cmp16(CallbackFrame& frame, u32 a, u32 b) noexcept { cmp<16>(frame, a, b); }
inline void cmp32(CallbackFrame& frame, u32 a, u32 b) noexcept { cmp<32>(frame, a, b); }
}
}
