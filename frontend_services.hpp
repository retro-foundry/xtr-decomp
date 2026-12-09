#pragma once


#include "native_callback.hpp"
#include "front_assets.h"
#include "front_music.h"
#include <array>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace xtr {

class AssetBytes {
public:
    AssetBytes() = default;
    ~AssetBytes() { xtr_asset_file_destroy(&file_); }
    AssetBytes(const AssetBytes&) = delete;
    AssetBytes& operator=(const AssetBytes&) = delete;
    AssetBytes(AssetBytes&& other) noexcept : file_(std::exchange(other.file_, {})) {}
    AssetBytes& operator=(AssetBytes&& other) noexcept {
        if (this != &other) {
            xtr_asset_file_destroy(&file_);
            file_ = std::exchange(other.file_, {});
        }
        return *this;
    }
    XtrAssetFile* storage() noexcept { return &file_; }
    const std::uint8_t* data() const noexcept { return file_.bytes; }
    std::size_t size() const noexcept { return file_.size; }
    bool empty() const noexcept { return file_.size == 0; }

private:
    XtrAssetFile file_{};
};

class FrontendServices {
    using Word = abi::u32;
    using Byte = abi::u8;
    using Cpu = abi::CallbackFrame;
    using Fatal = abi::FatalError;

public:
    static constexpr Word exec_base = XTR_FRONT_EXEC_BASE;
    static constexpr Word racing_library = 0x86a066;

    FrontendServices(abi::CallbackIO& runtime, const std::filesystem::path& asset_root,
                     std::span<const abi::u16> entropy = {}, std::optional<Word> replay_entropy = {},
                     std::filesystem::path save_dir = {})
        : runtime_(runtime), save_root_(path_utf8(save_dir)), entropy_(entropy),
          random_(entropy.empty() ? (replay_entropy ? *replay_entropy : std::random_device{}()) : 0) {
        const auto assets = std::filesystem::canonical(asset_root);
        asset_root_ = path_utf8(assets);
        packed_root_ = path_utf8(assets.parent_path() / "packed");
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
        case XTR_FRONT_LIST_SOUNDS: case XTR_FRONT_LIST_TRACKS:
        case XTR_FRONT_FILE_SIZE: case XTR_FRONT_FILE_READ:
        case XTR_FRONT_FILE_SIZE_DIRECT: case XTR_FRONT_FILE_READ_DIRECT:
            asset_service(cpu);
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
        const auto directories = roots();
        const std::string file(name);
        const auto status = xtr_asset_read_setting(&directories, file.c_str(), dest, bytes);
        if (status == XTR_FILE_ABSENT) return false;
        check_file(status, name, 0x86db38);
        return true;
    }

    bool write_setup_file(const char* name, const Byte* bytes, Word size) const {
        const auto directories = roots();
        if (xtr_asset_write_setting(&directories, name, bytes, size) == XTR_FILE_OK) return true;
        std::fprintf(stderr, "Could not write XTR %s\n", name);
        return false;
    }

    void save_lap_times() const {
        if (save_root_.empty()) return;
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
        check_heap(xtr_front_heap_allocate_track(&heap_, service_memory(), pool, bytes, &address), 0x9fbe10);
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
        edit_frame(cpu, [&](auto& frame) { release_track_chunk(frame, address, size); });
    }

    std::string track_resource_name(Word address) {
        return address ? name_at(address, true) : std::string{};
    }

    AssetBytes read_data_asset(std::string_view name, Word caller, bool optional = false) const {
        const auto directories = roots();
        const std::string path(name);
        AssetBytes file;
        const auto status = xtr_asset_file_read(&directories, path.c_str(), XTR_FILE_ASSET, file.storage());
        if (!(optional && status == XTR_FILE_ABSENT)) check_file(status, name, caller);
        return file;
    }

#ifndef XTR_REFERENCE_CALLBACKS
    void race_module(Cpu& cpu, bool release, void* context, void (*call)(void*, Word)) {
        const XtrFrontMusicHost host{roots(), &runtime_.memory().native_data(), &heap_, &calls_, context, call};
        const auto fault = release ? xtr_front_music_release(&cpu, &host) : xtr_front_music_load(&cpu, &host);
        check_heap(fault.heap, fault.address);
        if (fault.reason) throw Fatal{fault.reason, fault.address};
        check_file(fault.file, fault.path, fault.address);
    }
#endif

    void release_race_program(Cpu& cpu) {
        edit_frame(cpu, [&](auto& frame) {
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

    XtrMenuMemory service_memory() {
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
    static void edit_frame(Cpu& cpu, Operation apply) {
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
        edit_frame(cpu, [&](auto& frame) {
            check_heap(xtr_front_heap_allocate(&heap_, service_memory(), &frame, recoverable), frame.pc);
        });
    }

    std::string name_at(Word address, bool allow_empty = false) {
        char name[XTR_FRONT_ASSET_NAME];
        if (const char* error = xtr_front_asset_name(service_memory(), address, allow_empty, name))
            throw Fatal{error, address};
        return name;
    }

    static std::string path_utf8(const std::filesystem::path& path) {
        const auto utf8 = path.generic_u8string();
        return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    }

    XtrAssetRoots roots() const noexcept { return {asset_root_.c_str(), packed_root_.c_str(), save_root_.c_str()}; }

    static void check_file(XtrFileStatus status, std::string_view name, Word location) {
        switch (status) {
        case XTR_FILE_OK: return;
        case XTR_FILE_NO_MEMORY: throw std::bad_alloc{};
        case XTR_FILE_INVALID_PATH: throw Fatal{"invalid relative FrontEnd asset path", location};
        case XTR_FILE_COMPRESSED: throw std::runtime_error("Compressed FrontEnd asset not staged: " + std::string(name));
        case XTR_FILE_PACKED_BACKDROP_MISSING:
            throw std::runtime_error("Packed FrontEnd Backdrop is missing from the asset stage");
        case XTR_FILE_ABSENT: case XTR_FILE_BAD_SIZE:
            throw std::runtime_error("Missing or invalid FrontEnd asset " + std::string(name));
        case XTR_FILE_IO: case XTR_FILE_CALLBACK_FAILED:
            throw std::runtime_error("Could not read FrontEnd asset " + std::string(name));
        }
    }

    void asset_service(Cpu& cpu) {
        const XtrFrontAssetHost host{roots(), service_memory(), &heap_, this,
            [](void* ctx, Word address, const Byte* bytes, std::size_t count) {
                return static_cast<FrontendServices*>(ctx)->runtime_.memory().load(address, bytes, count);
            },
        };
        edit_frame(cpu, [&](auto& frame) {
            const auto fault = xtr_front_asset_step(&frame, &host);
            if (fault.reason) throw Fatal{fault.reason, fault.address};
            check_file(fault.status, fault.name, fault.address);
        });
    }

    abi::CallbackIO& runtime_;
    std::string asset_root_, packed_root_, save_root_;
    XtrFrontHeap heap_{};
    std::span<const abi::u16> entropy_;
    std::size_t entropy_read_ = 0;
    std::mt19937 random_;
    unsigned calls_ = 0;
};
}
