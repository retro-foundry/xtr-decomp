#pragma once


#include "native_callback.hpp"
#include "front_heap.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <vector>

namespace xtr {
class FrontendServices {
    using Word = abi::u32;
    using Byte = abi::u8;
    using Cpu = abi::CallbackFrame;
    using Fatal = abi::FatalError;

public:
    static constexpr Word exec_base = 0x86a000;
    static constexpr Word racing_library = 0x86a066;

    FrontendServices(abi::CallbackIO& runtime, const std::filesystem::path& asset_root,
                     std::span<const abi::u16> entropy = {}, std::optional<Word> replay_entropy = {},
                     std::filesystem::path save_dir = {})
        : runtime_(runtime), assets_(std::filesystem::canonical(asset_root)), save_dir_(std::move(save_dir)),
          entropy_(entropy),
          random_(entropy.empty() ? (replay_entropy ? *replay_entropy : std::random_device{}()) : 0) {
        // The guest only uses the Exec token to address the two startup
        // allocation vectors. There is no OS or chipset mapped behind it.
        runtime_.write32(4, exec_base);
        if (!xtr_front_heap_init(&heap_)) throw std::bad_alloc{};
    }

    ~FrontendServices() { xtr_front_heap_destroy(&heap_); }
    FrontendServices(const FrontendServices&) = delete;
    FrontendServices& operator=(const FrontendServices&) = delete;

    bool handle(Cpu& cpu) {
        switch (cpu.pc) {
        case 0x87bfb0: { // FrontEnd RNG formerly took a word from VHPOSR.
            const auto word = frontend_entropy();
            cpu.d[1] = (cpu.d[1] & 0xffff0000u) | word;
            abi::sem::logic_flags16(cpu, word);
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
            result(cpu, xtr_front_heap_largest_fast(&heap_));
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

    abi::u16 frontend_entropy() {
        if (!entropy_.empty() && entropy_read_ >= entropy_.size())
            throw Fatal{"more FrontEnd entropy reads than the original witness", 0x87bfb0};
        return entropy_.empty() ? static_cast<abi::u16>(random_()) : entropy_[entropy_read_++];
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

    void reserve_fast_program(Word address, Word bytes) {
        check_heap(xtr_front_heap_claim(&heap_, false, address, bytes), address,
                   "XTR canonical Race fast pool is not available");
    }

    void reserve_low_program(Word address, Word bytes) {
        check_heap(xtr_front_heap_claim(&heap_, true, address, bytes), address,
                   "XTR Race low pool overlaps live FrontEnd data");
    }

    Word allocate_track_chunk(Word bytes, XtrCoursePool pool = XTR_COURSE_FAST) {
        Word address;
        check_heap(xtr_front_heap_allocate_track(&heap_, heap_memory(), pool, bytes, &address), 0x9fbe10);
        return address;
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

    void release_track_chunk(XtrCallbackState& frame, Word address, Word size) {
        check_heap(xtr_front_heap_release(&heap_, &frame, address, size), frame.pc);
    }

    void release_chunk(Cpu& cpu, Word address, Word size) {
        edit_heap_frame(cpu, [&](auto& frame) { release_track_chunk(frame, address, size); });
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
        edit_heap_frame(cpu, [&](auto& frame) {
            check_heap(xtr_front_heap_release_race_image(&heap_, &frame), frame.pc);
        });
    }

private:
    static constexpr Word lap_times_memory = 0x878b3c, lap_times_size = 0x2600;

    static void check_heap(XtrFrontHeapStatus status, Word location, const char* exhausted = "native FrontEnd arena exhausted") {
        switch (status) {
        case XTR_FRONT_HEAP_OK: return;
        case XTR_FRONT_HEAP_NO_MEMORY: throw std::bad_alloc{};
        case XTR_FRONT_HEAP_UNSUPPORTED_FLAGS: throw Fatal{"unsupported FrontEnd allocation flags", location};
        case XTR_FRONT_HEAP_EXHAUSTED: throw Fatal{exhausted, location};
        case XTR_FRONT_HEAP_BAD_RELEASE: throw Fatal{"FrontEnd released an unknown allocation", location};
        case XTR_FRONT_HEAP_NO_FAST_IMAGE: throw Fatal{"XTR Race return has no reserved fast allocation", location};
        }
    }

    XtrMenuMemory heap_memory() {
        return {this, [](void* raw, Word address, Word bytes) -> Byte* {
            auto& memory = static_cast<FrontendServices*>(raw)->runtime_.memory();
#ifdef XTR_REFERENCE_CALLBACKS
            if (auto* first = memory.host_ptr(address); first && bytes &&
                memory.host_ptr(address + bytes - 1) == first + (bytes - 1)) return first;
#else
            if (auto* p = memory.span(address, bytes)) return p;
#endif
            throw Fatal{"unmapped FrontEnd allocation", address};
        }};
    }

    template<class Operation>
    static void edit_heap_frame(Cpu& cpu, Operation apply) {
#ifdef XTR_REFERENCE_CALLBACKS
        XtrCallbackState frame{};
        for (unsigned i = 0; i < 8; ++i) {
            frame.a[i] = cpu.a[i];
            frame.d[i] = cpu.d[i];
        }
        frame.pc = cpu.pc;
        xtr_callback_set_flags(&frame, cpu.ccr());
        apply(frame);
        for (unsigned i = 0; i < 8; ++i) {
            cpu.a[i] = frame.a[i];
            cpu.d[i] = frame.d[i];
        }
        cpu.pc = frame.pc;
        cpu.set_ccr(xtr_callback_flags(&frame));
#else
        apply(cpu);
#endif
    }

    static void result(Cpu& cpu, Word value) noexcept {
        cpu.d[0] = value;
        abi::sem::logic_flags32(cpu, value);
    }

    void allocate(Cpu& cpu, bool recoverable = false) {
        edit_heap_frame(cpu, [&](auto& frame) {
            check_heap(xtr_front_heap_allocate(&heap_, heap_memory(), &frame, recoverable), frame.pc);
        });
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
            if (!fixed_read(name, dest, bytes.size()) && !xtr_front_heap_contains(&heap_, dest, bytes.size()))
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
        const bool deathmatch = static_cast<abi::u16>(cpu.d[1]) == 4;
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

    abi::CallbackIO& runtime_;
    std::filesystem::path assets_;
    std::filesystem::path save_dir_;
    XtrFrontHeap heap_{};
    std::span<const abi::u16> entropy_;
    std::size_t entropy_read_ = 0;
    std::mt19937 random_;
    unsigned calls_ = 0;
};
}
