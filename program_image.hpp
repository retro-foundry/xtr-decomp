#pragma once

#include "native_callback.hpp"
#include "program_data.h"

#include <span>
#include <stdexcept>

namespace xtr {
// Ownership of the bytes remains with the caller. This adapter works with
// either the game's storage or the original-execution probe's memory.
class ProgramImage {
public:
    using Byte = std::uint8_t;
    using Word = std::uint32_t;
    using Pool = XtrProgramPool;

    explicit ProgramImage(std::span<const Byte> bytes) {
        require(xtr_program_parse(&image_, bytes.data(), bytes.size()));
    }
    Word entry() const noexcept { return image_.entry; }
    std::size_t hunk_count() const noexcept { return image_.count; }

    void require_pools(std::span<const Pool> pools) const {
        require(xtr_program_check_pools(&image_, pools.data(), pools.size()));
    }

    void install(abi::HostStorage& ram) const {
        const XtrProgramTarget target{
            &ram,
            [](void* context, Word start, Word size) {
                const auto& storage = *static_cast<abi::HostStorage*>(context);
                const Word end = start + size;
                if ((start & storage.address_mask()) != start ||
                    ((end - 1) & storage.address_mask()) != end - 1)
                    return false;
                for (Word address = start; address < end;
                     address = (address | abi::HostStorage::kPageMask) + 1)
                    if (!storage.is_ram(address)) return false;
                return true;
            },
            [](void* context, Word start, const Byte* bytes, Word size) {
                return static_cast<abi::HostStorage*>(context)->load(start, bytes, size);
            },
        };
        require(xtr_program_install(&image_, target));
    }

    void verify(const abi::HostStorage& ram) const {
        for (Word h = 0; h < image_.count; ++h) {
            const auto& hunk = image_.hunks[h];
            for (Word i = 0; i < hunk.size; ++i)
                if (ram.peek8(hunk.start + i) != image_.bytes[hunk.offset + i])
                    throw std::runtime_error("Installed XTR program bytes differ");
        }
    }

private:
    static void require(XtrProgramStatus status) {
        if (const char* message = xtr_program_error(status))
            throw std::runtime_error(message);
    }

    XtrProgramData image_{};
};
}
