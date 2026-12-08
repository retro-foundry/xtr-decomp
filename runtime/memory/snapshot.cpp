#include "amiga_recomp/snapshot.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace arecomp {
bool validate_snapshot_banks(const std::vector<SnapshotBank>& banks, u64 address_limit,
                             std::string& error) {
    error.clear();
    if (banks.empty()) { error = "snapshot needs at least one bank"; return false; }
    for (std::size_t i = 0; i < banks.size(); ++i) {
        const auto& bank = banks[i];
        const u64 end = static_cast<u64>(bank.address) + bank.size;
        if (bank.path.empty() || bank.size == 0 || end > address_limit) {
            error = "invalid snapshot bank path, size or address range: " + bank.path;
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            const auto& other = banks[j];
            if (bank.address < static_cast<u64>(other.address) + other.size && other.address < end) {
                error = "overlapping snapshot banks: " + other.path + " and " + bank.path;
                return false;
            }
        }
    }
    return true;
}

bool read_snapshot_banks(const std::string& directory, const std::vector<SnapshotBank>& banks,
                         std::vector<std::vector<u8>>& output, std::string& error) {
    if (!validate_snapshot_banks(banks, 0x1000000ull, error)) return false;
    std::vector<std::vector<u8>> candidate;
    for (const auto& bank : banks) {
        const auto path = std::filesystem::path(directory) / std::filesystem::path(bank.path);
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f) { error = "cannot open snapshot bank: " + path.string(); return false; }
        if (f.tellg() != static_cast<std::streamoff>(bank.size)) {
            error = "snapshot bank must contain exactly " + std::to_string(bank.size) + " bytes: " + path.string();
            return false;
        }
        std::vector<u8> data(bank.size);
        f.seekg(0);
        if (!f.read(reinterpret_cast<char*>(data.data()), bank.size) ||
            f.peek() != std::char_traits<char>::eof()) {
            error = "snapshot bank read/size changed: " + path.string();
            return false;
        }
        candidate.push_back(std::move(data));
    }
    output.swap(candidate);
    return true;
}

bool load_snapshot_banks(GuestMemory& memory, const std::string& directory,
                         const std::vector<SnapshotBank>& banks, std::string& error) {
    if (!validate_snapshot_banks(banks, static_cast<u64>(memory.address_mask()) + 1, error)) return false;
    std::vector<std::vector<u8>> data;
    if (!read_snapshot_banks(directory, banks, data, error)) return false;
    // Validate every destination before modifying any bank, including read-only
    // ROM backing. MMIO is never accessed and address masking cannot wrap writes.
    for (const auto& bank : banks) {
        for (u64 at = bank.address, end = at + bank.size; at < end;) {
            if (!memory.host_ptr(static_cast<u32>(at))) {
                error = "snapshot bank is not fully backed by memory: " + bank.path;
                return false;
            }
            at += std::min<u64>(end - at, GuestMemory::kPageSize - (at & GuestMemory::kPageMask));
        }
    }
    for (std::size_t i = 0; i < banks.size(); ++i) {
        const auto& bank = banks[i];
        for (u64 at = bank.address, end = at + bank.size; at < end;) {
            const auto count = static_cast<std::size_t>(std::min<u64>(end - at,
                GuestMemory::kPageSize - (at & GuestMemory::kPageMask)));
            std::memcpy(memory.host_ptr(static_cast<u32>(at)), data[i].data() + (at - bank.address), count);
            at += count;
        }
    }
    return true;
}
} // namespace arecomp
