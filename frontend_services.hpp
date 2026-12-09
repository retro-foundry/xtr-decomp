#pragma once


#include "native_callback.hpp"
#include "frontend_services.h"
#include "front_music.h"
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

// Temporary C++ path/error adapter, shared with original-execution probes.
class FrontendServices {
    using Word = abi::u32;
    using Byte = abi::u8;
    using Cpu = abi::CallbackFrame;
    using Fatal = abi::FatalError;

public:
    static constexpr Word exec_base = XTR_FRONT_EXEC_BASE;
    static constexpr Word racing_library = XTR_RACING_LIBRARY;

    FrontendServices(abi::CallbackIO& runtime, const std::filesystem::path& asset_root,
                     std::span<const abi::u16> entropy = {}, std::optional<Word> replay_entropy = {},
                     std::filesystem::path save_dir = {})
        : runtime_(runtime), save_root_(path_utf8(save_dir)) {
        const auto assets = std::filesystem::canonical(asset_root);
        asset_root_ = path_utf8(assets);
        packed_root_ = path_utf8(assets.parent_path() / "packed");
        const XtrAssetRoots roots{asset_root_.c_str(), packed_root_.c_str(), save_root_.c_str()};
        const Word seed = !entropy.empty() ? 0 : replay_entropy ? *replay_entropy : std::random_device{}();
        const XtrFrontServiceMemory binding{
            service_memory(),
            [](void* ctx, Word address) { return static_cast<FrontendServices*>(ctx)->runtime_.read32(address); },
            [](void* ctx, Word address, const Byte* bytes, std::size_t count) {
                return static_cast<FrontendServices*>(ctx)->runtime_.memory().load(address, bytes, count);
            },
        };
        if (!xtr_front_services_open(&instance_, binding, roots, entropy.data(), entropy.size(), seed))
            throw std::bad_alloc{};
    }

    ~FrontendServices() { xtr_front_services_close(&instance_); }
    FrontendServices(const FrontendServices&) = delete;
    FrontendServices& operator=(const FrontendServices&) = delete;

    bool handle(Cpu& cpu) {
        bool handled;
        edit_frame(cpu, [&](auto& frame) {
            XtrFrontServiceFault fault;
            handled = xtr_front_service_call(&instance_, &frame, &fault);
            require(fault);
        });
        return handled;
    }

    unsigned calls() const noexcept { return instance_.calls; }
    bool matched_entropy() const noexcept { return instance_.entropy_read == instance_.entropy_count; }

    abi::u16 frontend_entropy() {
        abi::u16 word;
        require(xtr_front_service_entropy(&instance_, &word));
        return word;
    }

    bool read_startup_setting(const char* name, Byte* dest, Word bytes) const {
        const auto status = xtr_front_service_read_setting(&instance_, name, dest, bytes);
        if (status == XTR_FILE_ABSENT) return false;
        check_file(status, name, 0x86db38);
        return true;
    }

    bool write_setup_file(const char* name, const Byte* bytes, Word size) const {
        return xtr_front_service_write_setting(&instance_, name, bytes, size);
    }

    void save_lap_times() const { xtr_front_service_save_lap_times(&instance_); }

    XtrFrontHeap& native_heap() noexcept { return instance_.heap; }
    XtrAssetRoots asset_roots() const noexcept { return instance_.roots; }
    void require_boot_asset(XtrFileStatus status, const char* name, Word caller) const {
        if (status != XTR_FILE_OK) check_file(status, name, caller);
    }

    Word allocate_track_chunk(Word bytes, XtrCoursePool pool = XTR_COURSE_FAST) {
        Word address;
        require(xtr_front_service_alloc_track(&instance_, bytes, pool, &address));
        return address;
    }

    Word allocate_race_block(Cpu& cpu, Word bytes, Word flags) {
        edit_frame(cpu, [&](auto& f) { require(xtr_front_service_alloc_race(&instance_, &f, bytes, flags)); });
        return cpu.d[0];
    }

    void release_race_block(Cpu& cpu, Word address, Word size) {
        edit_frame(cpu, [&](auto& f) { require(xtr_front_service_release_race(&instance_, &f, address, size)); });
    }

    void release_track_chunk(XtrCallbackState& frame, Word address, Word size) {
        require(xtr_front_service_release_track(&instance_, &frame, address, size));
    }

    std::string track_resource_name(Word address) {
        if (!address) return {};
        char name[XTR_FRONT_ASSET_NAME];
        if (const char* error = xtr_front_asset_name(service_memory(), address, true, name))
            throw Fatal{error, address};
        return name;
    }

    AssetBytes read_data_asset(const char* name, Word caller, bool optional = false) const {
        AssetBytes file;
        const auto status = xtr_asset_file_read(&instance_.roots, name, XTR_FILE_ASSET, file.storage());
        if (!(optional && status == XTR_FILE_ABSENT)) check_file(status, name, caller);
        return file;
    }

#ifndef XTR_REFERENCE_CALLBACKS
    void race_module(Cpu& cpu, bool release, void* context, void (*call)(void*, Word)) {
        const XtrFrontMusicHost host{instance_.roots, &runtime_.memory().native_data(),
                                    &instance_.heap, &instance_.calls, context, call};
        const auto fault = release ? xtr_front_music_release(&cpu, &host) : xtr_front_music_load(&cpu, &host);
        require(xtr_front_service_heap_fault(fault.heap, fault.address));
        if (fault.reason) throw Fatal{fault.reason, fault.address};
        check_file(fault.file, fault.path, fault.address);
    }
#endif

private:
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

    static std::string path_utf8(const std::filesystem::path& path) {
        const auto bytes = path.generic_u8string();
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    static void require(const XtrFrontServiceFault& fault) {
        if (fault.reason) throw Fatal{fault.reason, fault.address};
        check_file(fault.file, fault.name, fault.address);
    }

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

    abi::CallbackIO& runtime_;
    std::string asset_root_, packed_root_, save_root_;
    XtrFrontServices instance_{};
};
}
