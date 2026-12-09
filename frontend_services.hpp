#pragma once

#include "amiga_recomp/runtime.hpp"
#include "amiga_recomp/semantics.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <vector>

namespace xtr {
class FrontendServices {
    using Word = arecomp::u32;
    using Byte = arecomp::u8;
    using Cpu = arecomp::M68kState;
    using Runtime = arecomp::Runtime;
    using Fatal = arecomp::FatalError;

public:
    static constexpr Word exec_base = 0x86a000;
    static constexpr Word racing_library = 0x86a066;

    FrontendServices(Runtime& runtime, const std::filesystem::path& asset_root,
                     std::span<const arecomp::u16> entropy = {}, std::optional<Word> replay_entropy = {},
                     std::filesystem::path save_dir = {})
        : runtime_(runtime), assets_(std::filesystem::canonical(asset_root)), save_dir_(std::move(save_dir)),
          entropy_(entropy),
          random_(entropy.empty() ? (replay_entropy ? *replay_entropy : std::random_device{}()) : 0) {
        // The guest only uses the Exec token to address the two startup
        // allocation vectors. There is no OS or chipset mapped behind it.
        runtime_.write32(4, exec_base);
    }

    bool handle(Cpu& cpu) {
        switch (cpu.pc) {
        case 0x87bfb0: { // FrontEnd RNG formerly took a word from VHPOSR.
            const auto word = frontend_entropy();
            cpu.d[1] = (cpu.d[1] & 0xffff0000u) | word;
            arecomp::sem::logic_flags16(cpu, word);
            cpu.pc += 6;
            ++calls_;
            return true;
        }
        case 0x9fb2d0: // Original Takeover.library is absent in cold WHDLoad.
            result(cpu, 0);
            break;
        case 0x9fb956: // Patched OpenLibrary entry at FrontEnd $86c402.
            if (cpu.d[0] || name_at(cpu.a[1]) != "XTremeRacing.library")
                throw Fatal{"unrecognized FrontEnd library request", cpu.pc};
            result(cpu, racing_library);
            break;
        case 0x9fb25a: // WHDLoad lists the assets on the original Sounds: volume.
            list_sound_sets(cpu);
            break;
        case 0x9fb1ba: // WHDLoad track catalogue used by the original picker.
            list_tracks(cpu);
            break;
        case exec_base - 0xc6:
            if (cpu.a[6] != exec_base)
                throw Fatal{"invalid FrontEnd allocator handle", cpu.pc};
            allocate(cpu);
            break;
        case exec_base - 0xd2: {
            if (cpu.a[6] != exec_base)
                throw Fatal{"invalid FrontEnd allocator handle", cpu.pc};
            release_chunk(cpu, cpu.a[1], cpu.d[0]);
            break;
        }
        case exec_base - 0xd8: // Race queries the largest available Fast RAM block.
            if (cpu.a[6] != exec_base || cpu.d[1] != 0x20004)
                throw Fatal{"unsupported XTR available-memory query", cpu.pc};
            result(cpu, fast_.largest());
            break;
        case racing_library - 0x30: // Raw file size, consumed at $86db38.
        case racing_library - 0x36: // Read into A1, zero status on success.
            if (cpu.a[6] != racing_library)
                throw Fatal{"invalid FrontEnd file service handle", cpu.pc};
            read_asset(cpu, cpu.pc == racing_library - 0x30);
            break;
        case 0x9fb98e: // File size/read called directly by the original track loader.
        case 0x9fb9e0:
            read_asset(cpu, cpu.pc == 0x9fb98e);
            break;
        default:
            return false;
        }
        cpu.pc = runtime_.pop32(cpu);
        ++calls_;
        return true;
    }

    unsigned calls() const noexcept { return calls_; }
    bool matched_entropy() const noexcept { return entropy_read_ == entropy_.size(); }

    arecomp::u16 frontend_entropy() {
        if (!entropy_.empty() && entropy_read_ >= entropy_.size())
            throw Fatal{"more FrontEnd entropy reads than the original witness", 0x87bfb0};
        return entropy_.empty() ? static_cast<arecomp::u16>(random_()) : entropy_[entropy_read_++];
    }

    bool read_startup_setting(std::string_view name, Byte* dest, Word bytes) const {
        auto path = member_path(assets_, std::filesystem::path(name));
        if (!save_dir_.empty()) {
            const auto save = save_dir_ / name;
            std::error_code error;
            if (std::filesystem::file_size(save, error) == bytes && !error) path = save;
        }
        if (!std::filesystem::exists(path)) return false;
        const auto file = asset_bytes(path, name, false);
        if (file.size() != bytes)
            throw std::runtime_error("Invalid XTR startup settings size for " + path.string());
        std::copy(file.begin(), file.end(), dest);
        return true;
    }

    bool write_setup_file(const char* name, const Byte* bytes, Word size) const {
        if (save_dir_.empty()) return true;
        std::error_code error;
        std::filesystem::create_directories(save_dir_, error);
        if (!error) {
            const auto temp = save_dir_ / (std::string(name) + ".tmp");
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (file) {
                file.write(reinterpret_cast<const char*>(bytes), size);
                file.close();
                if (file) {
                    std::filesystem::rename(temp, save_dir_ / name, error);
                    if (!error) return true;
                }
            }
        }
        std::fprintf(stderr, "Could not write XTR %s\n", name);
        return false;
    }

    void save_lap_times() const {
        if (save_dir_.empty()) return;
        std::array<Byte, lap_times_size> bytes;
        for (Word n = 0; n < bytes.size(); ++n) bytes[n] = runtime_.memory().peek8(lap_times_memory + n);
        write_setup_file(".laptimes", bytes.data(), static_cast<Word>(bytes.size()));
    }

    void reserve_fast_program(Word base, Word size) {
        if (!fast_.has_free(base, size))
            throw Fatal{"XTR canonical Race fast pool is not available", base};
        fast_.claim(base, size);
    }

    void reserve_low_program(Word base, Word size) {
        if (!low_.has_free(base, size))
            throw Fatal{"XTR Race low pool overlaps live FrontEnd data", base};
        low_.claim(base, size);
    }

    enum class TrackPool { fast, reverse_fast, samples };

    Word allocate_track_chunk(Word bytes, TrackPool pool = TrackPool::fast) {
        Cpu request{};
        request.pc = 0x9fbe10;
        request.d[0] = bytes;
        request.d[1] = pool == TrackPool::reverse_fast ? 0x40000u : 0;
        (pool == TrackPool::samples ? low_ : fast_).allocate(runtime_, request, true);
        return request.d[0];
    }

    Word allocate_race_block(Cpu& cpu, Word bytes, Word flags) {
        cpu.a[6] = exec_base;
        cpu.d[0] = bytes;
        cpu.d[1] = flags;
        allocate(cpu, true);
        ++calls_;
        return cpu.d[0];
    }

    void release_race_block(Cpu& cpu, Word address, Word size) {
        cpu.a[6] = exec_base;
        release_chunk(cpu, address, size);
        ++calls_;
    }

    void release_chunk(Cpu& cpu, Word address, Word size) {
        cpu.a[1] = address;
        cpu.d[0] = size;
        Arena& arena = address < 0x1f0000 ? low_ : fast_;
        arena.release(cpu);
    }

    std::string track_resource_name(Word address) {
        return address ? name_at(address, true) : std::string{};
    }

    std::vector<Byte> read_data_asset(std::string_view name, Word caller, bool optional = false) const {
        const auto path = relative_asset_path(name, caller);
        const auto member = member_path(assets_, path);
        if (optional && !std::filesystem::exists(member)) return {};
        return asset_bytes(member, name, true);
    }

    void release_race_program(Cpu& cpu) {
        cpu.a[1] = cpu.d[4];
        cpu.d[0] = cpu.d[7];
        low_.release(cpu);
        // The fast pages are reserved before course loading, and remain
        // unavailable to other native allocations between Race launches.
        if (!fast_.contains(cpu.d[5], cpu.d[6]))
            throw Fatal{"XTR Race return has no reserved fast allocation", cpu.pc};
    }

private:
    static constexpr Word lap_times_memory = 0x878b3c, lap_times_size = 0x2600;
    class Arena {
    public:
        Arena(Word begin, Word end) : head_(begin - 8), free_{{begin, end - begin}} {}

        void allocate(Runtime& runtime, Cpu& cpu, bool recoverable = false) {
            const Word requested = cpu.d[0];
            const Word size = aligned(requested);
            const bool reverse = (cpu.d[1] & 0x40000u) != 0;
            const auto fits = [size](const auto& span) { return span.second >= size; };
            auto free = free_.end();
            if (reverse) {
                const auto tail = std::find_if(free_.rbegin(), free_.rend(), fits);
                if (tail != free_.rend()) free = std::prev(tail.base());
            } else free = std::ranges::find_if(free_, fits);
            if ((!size || free == free_.end()) && recoverable) {
                result(cpu, 0);
                return;
            }
            if (!size || free == free_.end())
                throw Fatal{"native FrontEnd arena exhausted", cpu.pc};
            const auto [start, available] = *free;
            const Word base = reverse ? start + available - size : start;
            const Word previous = free == free_.begin() ? head_ : std::prev(free)->first;
            free_.erase(free);
            if (available != size)
                free_.emplace(reverse ? start : base + size, available - size);
            live_.emplace(base, requested);
            // The observed WHDLoad service clears complete requested longs,
            // even when the caller did not pass MEMF_CLEAR.
            for (Word offset = 0; offset < (requested & ~3u); offset += 4)
                runtime.write32(base + offset, 0);
            cpu.a[0] = requested >= 4 ? base + (requested & ~3u) : requested;
            cpu.a[1] = previous;
            cpu.d[1] = 0;
            cpu.x = 0;
            result(cpu, base);
        }

        void release(Cpu& cpu) {
            Word base = cpu.a[1];
            const auto used = live_.find(base);
            // The original course loader may free an aligned allocation
            // with the unpadded payload count (e.g. $8bcbe for $8bcc0).
            if (used == live_.end() || aligned(used->second) != aligned(cpu.d[0]))
                throw Fatal{"FrontEnd released an unknown allocation", cpu.pc};
            const Word size = aligned(used->second);
            live_.erase(used);
            auto next = free_.lower_bound(base);
            Word total = size;
            if (next != free_.begin()) {
                const auto prior = std::prev(next);
                if (prior->first + prior->second == base) {
                    base = prior->first;
                    total = arecomp::sem::add<32>(cpu, prior->second, size);
                    free_.erase(prior);
                }
            }
            cpu.d[0] = size;
            cpu.a[0] = head_;
            cpu.a[1] = base;
            if (next == free_.end()) {
                cpu.d[1] = 0;
                arecomp::sem::logic_flags32(cpu, 0);
            } else {
                cpu.d[1] = base + total;
                arecomp::sem::cmp32(cpu, cpu.d[1], next->first);
                if (cpu.z) {
                    cpu.d[1] = next->second;
                    total = arecomp::sem::add<32>(cpu, total, next->second);
                    free_.erase(next);
                }
            }
            free_.emplace(base, total);
        }

        bool contains(Word base, std::size_t size) const {
            const auto row = live_.find(base);
            return row != live_.end() && size <= row->second;
        }

        Word largest() const noexcept {
            Word size = 0;
            for (const auto& span : free_) size = std::max(size, span.second);
            return size;
        }

        bool has_free(Word base, Word size) const {
            const auto next = free_.upper_bound(base);
            if (!size || (base | size) & 7u || next == free_.begin()) return false;
            const auto [start, length] = *std::prev(next);
            return base >= start && size <= length && base - start <= length - size;
        }

        void claim(Word base, Word size) {
            const auto span = std::prev(free_.upper_bound(base));
            const auto [start, length] = *span;
            const Word end = start + length;
            free_.erase(span);
            if (start < base) free_.emplace(start, base - start);
            if (base + size < end) free_.emplace(base + size, end - base - size);
            live_.emplace(base, size);
        }

    private:
        static Word aligned(Word size) noexcept {
            return size <= 0xa00000 ? (size + 7) & ~7u : 0;
        }
        Word head_;
        std::map<Word, Word> free_;
        std::map<Word, Word> live_;
    };

    static void result(Cpu& cpu, Word value) noexcept {
        cpu.d[0] = value;
        arecomp::sem::logic_flags32(cpu, value);
    }

    void allocate(Cpu& cpu, bool recoverable = false) {
        if (cpu.d[1] & ~0x50003u)
            throw Fatal{"unsupported FrontEnd allocation flags", cpu.pc};
        Arena& arena = cpu.d[1] & 2u ? low_ : fast_;
        arena.allocate(runtime_, cpu, recoverable);
    }

    std::string name_at(Word address, bool allow_empty = false) {
        std::string name;
        for (Word i = 0; i < 96; ++i) {
            const Byte byte = runtime_.read8(address + i);
            if (!byte && (allow_empty || !name.empty())) return name;
            if (byte < 0x20 || byte >= 0x7f)
                throw Fatal{"invalid FrontEnd file name", address};
            name.push_back(static_cast<char>(byte));
        }
        throw Fatal{"unterminated FrontEnd file name", address};
    }

    bool fixed_read(std::string_view name, Word dest, std::size_t size) const {
        constexpr struct { std::string_view name; Word dest; std::size_t size; } files[] = {
            {".preferences", 0x8785f2, 106}, {".extendedprefs", 0x87865c, 106},
            {".scrprefs", 0x878730, 1024}, {".controls", 0x877eea, 56},
            {".laptimes", 0x878b3c, 9728},
        };
        return std::ranges::any_of(files, [&](const auto& file) {
            return file.name == name && file.dest == dest && file.size == size;
        });
    }

    static std::string fold(std::string input) {
        for (auto& ch : input) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        return input;
    }

    static std::filesystem::path member_path(const std::filesystem::path& root,
                                             const std::filesystem::path& relative) {
        auto path = root / relative;
        if (std::filesystem::is_regular_file(path)) return path;
        // Amiga asset lookup is case-insensitive. In particular the original
        // loader appends .trk while some supplied members end in .Trk.
        path = root;
        for (const auto& component : relative) {
            if (!std::filesystem::is_directory(path)) return root / relative;
            auto candidate = path / component;
            if (!std::filesystem::exists(candidate)) {
                const auto wanted = fold(component.string());
                for (const auto& item : std::filesystem::directory_iterator(path))
                    if (fold(item.path().filename().string()) == wanted) {
                        candidate = item.path();
                        break;
                    }
            }
            path = std::move(candidate);
        }
        return path;
    }

    static std::filesystem::path relative_asset_path(std::string_view name, Word address) {
        if (name.find_first_of(":\\") != std::string_view::npos)
            throw Fatal{"unsupported FrontEnd file request", address};
        const std::filesystem::path path(name);
        if (path.is_absolute() || std::ranges::any_of(path, [](const auto& part) {
                return part == ".." || part == ".";
            }))
            throw Fatal{"invalid relative FrontEnd asset path", address};
        return path;
    }

    static std::vector<Byte> asset_bytes(const std::filesystem::path& actual_path, std::string_view name,
                                         bool unpacked) {
        std::ifstream input(actual_path, std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (size <= 0 || size > 0x800000)
            throw std::runtime_error("Missing or invalid FrontEnd asset " + std::string(name));
        input.seekg(0);
        std::vector<Byte> bytes(static_cast<std::size_t>(size));
        if (!input.read(reinterpret_cast<char*>(bytes.data()), size))
            throw std::runtime_error("Could not read FrontEnd asset " + std::string(name));
        constexpr std::string_view compressed = "XPKZ";
        if (unpacked && bytes.size() >= compressed.size() &&
            std::equal(compressed.begin(), compressed.end(), bytes.begin()))
            throw std::runtime_error("Compressed FrontEnd asset not staged: " + std::string(name));
        return bytes;
    }

    void read_asset(Cpu& cpu, bool size_only) {
        const auto name = name_at(cpu.a[0]);
        const auto path = relative_asset_path(name, cpu.a[0]);
        const auto packed = cpu.d[1] == 1 ? member_path(assets_.parent_path() / "packed", path)
                                         : std::filesystem::path{};
        const bool has_packed_asset = cpu.d[1] == 1 && std::filesystem::is_regular_file(packed);
        if (cpu.d[1] == 1 && name == "Gfx/Backdrop.raw" && !has_packed_asset)
            throw std::runtime_error("Packed FrontEnd Backdrop is missing from the asset stage");
        auto actual_path = has_packed_asset ? packed : member_path(assets_, path);
        if (name == ".laptimes" && !save_dir_.empty()) {
            std::error_code error;
            const auto save = save_dir_ / ".laptimes";
            if (std::filesystem::file_size(save, error) == lap_times_size && !error)
                actual_path = save;
        }
        if (size_only && path.parent_path() == "Worlds") {
            std::error_code error;
            if (std::filesystem::status(actual_path, error).type() == std::filesystem::file_type::not_found) {
                // A missing optional World preview returns a negative size.
                // The original caller then draws its no-preview caption.
                result(cpu, 0xffffffffu);
                return;
            }
        }
        const auto bytes = asset_bytes(actual_path, name, cpu.d[1] != 1);
        if (size_only) {
            result(cpu, static_cast<Word>(bytes.size()));
        } else {
            const Word dest = cpu.a[1];
            if (!fixed_read(name, dest, bytes.size()) &&
                !low_.contains(dest, bytes.size()) && !fast_.contains(dest, bytes.size()))
                throw Fatal{"FrontEnd read outside its allocation", dest};
            if (!runtime_.memory().load(dest, bytes.data(), bytes.size()))
                throw Fatal{"unmapped FrontEnd file destination", dest};
            result(cpu, 0);
        }
    }

    void list_sound_sets(Cpu& cpu) {
        constexpr std::size_t stride = 32, capacity = 32;
        if (cpu.d[0] != stride || cpu.a[0] != 0x88400c)
            throw Fatal{"unexpected FrontEnd sound set table", cpu.pc};
        std::vector<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(assets_ / "Sounds")) {
            if (!entry.is_regular_file()) continue;
            const auto name = entry.path().filename().string();
            if (name.size() < 5) continue;
            if (fold(name.substr(name.size() - 4)) != ".sfx") continue;
            if (name.size() >= stride || names.size() >= capacity)
                throw Fatal{"FrontEnd sound set table capacity", cpu.pc};
            names.push_back(name);
        }
        // The supplied CD has one entry, default.Sfx. Sorting makes staged
        // directory reads stable on the host without relying on filesystem order.
        std::ranges::sort(names);
        Word dest = cpu.a[0];
        for (auto name : names) {
            std::ranges::replace(name, '.', '\0');
            if (!runtime_.memory().load(dest, reinterpret_cast<const Byte*>(name.c_str()), name.size() + 1))
                throw Fatal{"unmapped FrontEnd sound set table", dest};
            dest += stride;
        }
        if (!names.empty()) cpu.x = 0;
        result(cpu, static_cast<Word>(names.size()));
    }

    void list_tracks(Cpu& cpu) {
        constexpr Word table = 0x88096c, stride = 36, capacity = (0x882d6c - table) / stride;
        if (cpu.d[0] != stride || cpu.a[0] != table)
            throw Fatal{"unexpected XTR track catalogue table", cpu.pc};
        const bool deathmatch = static_cast<arecomp::u16>(cpu.d[1]) == 4;
        const unsigned mask = deathmatch ? 0x44 : 0xf0;
        const unsigned expected = deathmatch ? 0x44 : 0x30;
        std::vector<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(assets_ / "Tracks")) {
            if (!entry.is_regular_file()) continue;
            auto name = entry.path().filename().string();
            if (name.size() < 5 || fold(name.substr(name.size() - 4)) != ".trk") continue;
            // The shipped slave filters the byte immediately before the
            // extension. In particular, bonus tracks ending in B do not
            // appear in the ordinary Single Race picker.
            if ((static_cast<unsigned char>(name[name.size() - 5]) & mask) != expected) continue;
            if (name.size() >= stride || names.size() >= capacity)
                throw Fatal{"XTR track catalogue capacity", cpu.pc};
            names.push_back(std::move(name));
        }
        std::ranges::sort(names);
        Word dest = table;
        for (auto& name : names) {
            std::ranges::replace(name, '.', '\0');
            if (!runtime_.memory().load(dest, reinterpret_cast<const Byte*>(name.data()), name.size()))
                throw Fatal{"unmapped XTR track catalogue", dest};
            dest += stride;
        }
        if (!names.empty()) cpu.x = 0;
        result(cpu, static_cast<Word>(names.size()));
    }

    Runtime& runtime_;
    std::filesystem::path assets_;
    std::filesystem::path save_dir_;
    Arena low_{0xf158, 0x1f0000};
    Arena fast_{0x886d10, 0x9f1000};
    std::span<const arecomp::u16> entropy_;
    std::size_t entropy_read_ = 0;
    std::mt19937 random_;
    unsigned calls_ = 0;
};
}
