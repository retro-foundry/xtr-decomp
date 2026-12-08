#pragma once

#include "amiga_recomp/guest_memory.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace xtr {
// XTRP v1 contains only relocated Hunks and their allocation words. It does
// not contain guest CPU registers, a saved machine, or any device state.
class ProgramImage {
public:
    using Byte = std::uint8_t;
    using Word = std::uint32_t;

    explicit ProgramImage(std::span<const Byte> bytes) : bytes_(bytes) {
        constexpr std::array<Byte, 4> magic{'X', 'T', 'R', 'P'};
        if (bytes.size() < 16 || !std::ranges::equal(bytes.first(4), magic) || word(4) != 1)
            throw std::runtime_error("Invalid XTR program image header");
        entry_ = word(8);
        const Word count = word(12);
        if (!count || count > 32) throw std::runtime_error("Invalid XTR program Hunk count");
        std::size_t offset = 16;
        for (Word i = 0; i < count; ++i) {
            if (offset > bytes.size() || bytes.size() - offset < 16)
                throw std::runtime_error("Truncated XTR program Hunk");
            const Word start = word(offset);
            const Word size = word(offset + 4);
            const Word allocation = word(offset + 8);
            // The two native RAM banks run from 0 through $9fffff.
            if ((start | size) & 3 || size < 12 || size != allocation ||
                start > 0xa00000u || size > 0xa00000u - start ||
                size > bytes.size() - offset - 8)
                throw std::runtime_error("Invalid XTR program Hunk span");
            for (const Hunk& prior : hunks_)
                if (start < prior.start + prior.size && prior.start < start + size)
                    throw std::runtime_error("Overlapping XTR program Hunks");
            hunks_.push_back({start, size, offset + 8});
            offset += 8u + size;
        }
        if (offset != bytes.size() || entry_ != hunks_.front().start + 8)
            throw std::runtime_error("Unexpected XTR program trailing data or entry");
        for (std::size_t i = 0; i < hunks_.size(); ++i) {
            const Word next = i + 1 == hunks_.size() ? 0 : (hunks_[i + 1].start + 4) / 4;
            if (word(hunks_[i].offset + 4) != next)
                throw std::runtime_error("Invalid XTR program SegList link");
        }
    }

    Word entry() const noexcept { return entry_; }
    std::size_t hunk_count() const noexcept { return hunks_.size(); }

    struct Pool { Word base, size; };
    void require_pools(std::span<const Pool> pools) const {
        for (const Hunk& hunk : hunks_)
            if (std::ranges::none_of(pools, [&](const Pool& pool) {
                    return hunk.start >= pool.base && hunk.size <= pool.size &&
                           hunk.start - pool.base <= pool.size - hunk.size;
                }))
                throw std::runtime_error("XTR program Hunk lies outside its reserved pools");
    }

    void install(arecomp::GuestMemory& ram) const {
        // Validate the complete installation before modifying any guest memory.
        for (const Hunk& hunk : hunks_) {
            const Word end = hunk.start + hunk.size;
            for (Word address = hunk.start; address < end;
                 address = (address | arecomp::GuestMemory::kPageMask) + 1)
                if (!ram.is_ram(address))
                    throw std::runtime_error("Unmapped XTR program Hunk destination");
            if ((hunk.start & ram.address_mask()) != hunk.start ||
                ((end - 1) & ram.address_mask()) != end - 1)
                throw std::runtime_error("XTR program Hunk would wrap the address space");
        }
        for (const Hunk& hunk : hunks_)
            if (!ram.load(hunk.start, bytes_.data() + hunk.offset, hunk.size))
                throw std::runtime_error("Couldn't install XTR program Hunk");
    }

    void verify(const arecomp::GuestMemory& ram) const {
        for (const Hunk& hunk : hunks_)
            for (Word i = 0; i < hunk.size; ++i)
                if (ram.peek8(hunk.start + i) != bytes_[hunk.offset + i])
                    throw std::runtime_error("Installed XTR program bytes differ");
    }

private:
    struct Hunk { Word start; Word size; std::size_t offset; };

    Word word(std::size_t at) const noexcept {
        return Word(bytes_[at]) << 24 | Word(bytes_[at + 1]) << 16 |
               Word(bytes_[at + 2]) << 8 | bytes_[at + 3];
    }

    std::span<const Byte> bytes_;
    std::vector<Hunk> hunks_;
    Word entry_{};
};
}
