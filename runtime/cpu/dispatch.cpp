#include "amiga_recomp/dispatch.hpp"
#include "amiga_recomp/guest_memory.hpp"

#include <cstring>

namespace arecomp {

void BlockTable::grow(std::size_t needed) {
    std::size_t capacity = 16;
    while (capacity < needed * 2) capacity <<= 1;

    std::vector<Slot> old;
    old.swap(slots_);
    slots_.assign(capacity, Slot{});
    mask_ = capacity - 1;
    count_ = 0;

    for (const Slot& s : old) {
        if (s.fn) add(s.address, s.fn, s.length);
    }
}

void BlockTable::add(GuestAddr address, BlockFn fn, u32 length) {
    if (slots_.empty() || (count_ + 1) * 2 > slots_.size()) grow(count_ + 1);
    std::size_t i = hash(address) & mask_;
    for (;;) {
        Slot& s = slots_[i];
        if (s.fn == nullptr) {
            s.address = address;
            s.fn = fn;
            s.length = length;
            ++count_;
            return;
        }
        if (s.address == address) {
            s.fn = fn;   // a later definition replaces an earlier one
            s.length = length;
            return;
        }
        i = (i + 1) & mask_;
    }
}

void BlockTable::build(const BlockEntry* entries, std::size_t count) {
    slots_.clear();
    guarded_.clear();
    mask_ = 0;
    count_ = 0;
    grow(count ? count : 1);
    for (std::size_t i = 0; i < count; ++i)
        add(entries[i].address, entries[i].fn, entries[i].length);
}

void BlockTable::add_guarded(GuestAddr address, BlockFn fn, std::string_view expected_bytes) {
    const auto [first, last] = guarded_.equal_range(address);
    for (auto it = first; it != last; ++it) {
        if (it->second.expected_bytes == expected_bytes) {
            it->second.fn = fn;
            return;
        }
    }
    guarded_.emplace(address, GuardedSlot{fn, expected_bytes});
}

namespace {

bool matches_instruction(const GuestMemory& memory, GuestAddr address, std::string_view bytes) {
    if (bytes.empty()) return false;
    if (const auto* live = memory.instruction_bytes(address, static_cast<u32>(bytes.size())))
        return std::memcmp(live, bytes.data(), bytes.size()) == 0;

    // Extension words can span pages backed by separate regions.
    for (u32 i = 0; i < bytes.size(); ++i) {
        const auto* live = memory.instruction_bytes(address + i, 1);
        if (!live || !memory.is_ram(address + i) || *live != static_cast<u8>(bytes[i]))
            return false;
    }
    return true;
}

} // namespace

BlockFn BlockTable::find_guarded(GuestAddr address, const GuestMemory& memory) const {
    if (guarded_.empty() || !memory.is_ram(address)) return nullptr;
    const auto [first, last] = guarded_.equal_range(address);
    for (auto it = first; it != last; ++it)
        if (matches_instruction(memory, address, it->second.expected_bytes)) return it->second.fn;
    return nullptr;
}

void BlockTable::invalidate(GuestAddr address) noexcept {
    if (slots_.empty()) return;
    std::size_t i = hash(address) & mask_;
    for (;;) {
        Slot& s = slots_[i];
        if (s.fn == nullptr) return;
        if (s.address == address) {
            if (s.valid) {
                s.valid = false;
                ++invalidated_;
            }
            return;
        }
        i = (i + 1) & mask_;
    }
}

void BlockTable::for_each(void (*fn)(void*, GuestAddr, u32), void* context) const {
    for (const Slot& s : slots_)
        if (s.fn != nullptr) fn(context, s.address, s.length);
}

} // namespace arecomp
