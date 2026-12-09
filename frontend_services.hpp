#pragma once


#include "native_callback.hpp"
#include "frontend_services.h"
#include <filesystem>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>

namespace xtr {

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

    XtrFrontHeap& native_heap() noexcept { return instance_.heap; }
    XtrFrontServices& native_services() noexcept { return instance_; }
    static void require_service(const XtrFrontServiceFault& fault) { require(fault); }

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
