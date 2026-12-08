// Explicit memory-bank inputs for captured machines. Device/CPU state is separate.
#pragma once
#include <string>
#include <vector>
#include "amiga_recomp/guest_memory.hpp"

namespace arecomp {
struct SnapshotBank {
    u32 address = 0;
    u32 size = 0;
    std::string path;
    bool executable = false;
};

bool validate_snapshot_banks(const std::vector<SnapshotBank>& banks, u64 address_limit,
                             std::string& error);
// Paths are relative to the supplied directory, or explicit absolute paths.
// Both output and guest memory remain unchanged on failure.
bool read_snapshot_banks(const std::string& directory, const std::vector<SnapshotBank>& banks,
                         std::vector<std::vector<u8>>& output, std::string& error);
bool load_snapshot_banks(GuestMemory& memory, const std::string& directory,
                         const std::vector<SnapshotBank>& banks, std::string& error);
} // namespace arecomp
