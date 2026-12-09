#pragma once

#include "frontend_art.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

namespace xtr {
inline std::string art_path_utf8(const std::filesystem::path& path) {
    const auto bytes = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}
inline void require_art(XtrArtFault fault, const std::filesystem::path& root) {
    if (fault.reason) throw std::runtime_error(fault.reason);
    if (fault.status == XTR_FILE_NO_MEMORY) throw std::bad_alloc{};
    if (fault.status != XTR_FILE_OK)
        throw std::runtime_error("Missing or invalid FrontEnd file: " + (root / fault.name).string());
}
using FrontendArtOwner = std::unique_ptr<XtrFrontendArt, decltype(&xtr_frontend_art_close)>;

inline FrontendArtOwner open_frontend_art(const std::filesystem::path& root) {
    XtrFrontendArt* art = nullptr;
    require_art(xtr_frontend_art_open(&art, art_path_utf8(root).c_str()), root);
    return FrontendArtOwner(art, xtr_frontend_art_close);
}

// The original data image adapter is separate from the staged chunky art.
template <typename Bytes>
void load_exact_file(const std::filesystem::path& path, Bytes& bytes) {
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
        file.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("Missing or invalid FrontEnd file: " + path.string());
}
}
