#include "track_chunks.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

std::string lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}

Bytes read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0) throw std::runtime_error("Could not size " + path.string());
    Bytes data(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(data.data()), length))
        throw std::runtime_error("Could not read " + path.string());
    return data;
}

std::uint32_t be32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | p[3];
}

void put16(std::uint8_t* p, unsigned value) {
    p[0] = std::uint8_t(value >> 8);
    p[1] = std::uint8_t(value);
}

void put32(std::uint8_t* p, std::uint32_t value) {
    put16(p, value >> 16);
    put16(p + 2, value);
}

struct Track {
    const std::map<std::string, fs::path>& paths;
    std::map<std::uint32_t, Bytes> allocations;
    std::uint32_t next = 8;
    Bytes asset;
    std::array<std::uint8_t, XTR_TRACK_DESCRIPTOR_BYTES> descriptor{};
    std::array<std::uint8_t, XTR_TRACK_HEADER_BYTES> header{};
    std::array<std::uint8_t, XTR_TRACK_TILES_NAME_BYTES> tiles{};
    std::array<std::uint8_t, XTR_TRACK_SOUND_NAME_BYTES> sound{};

    XtrTrackDecode decoder() {
        return {
            this,
            [](void* ctx, std::uint32_t size) {
                auto& self = *static_cast<Track*>(ctx);
                const auto address = self.next;
                self.next += (size + 7u) & ~7u;
                self.allocations.try_emplace(address, size);
                return address;
            },
            [](void* ctx, std::uint32_t address, std::uint32_t size) -> std::uint8_t* {
                auto& allocation = static_cast<Track*>(ctx)->allocations.at(address);
                if (allocation.size() < size)
                    throw std::runtime_error("track read exceeds allocation");
                return allocation.data();
            },
            [](void* ctx, const char* relative, XtrTrackAsset* output) {
                auto& self = *static_cast<Track*>(ctx);
                const auto member = self.paths.find(lower(relative));
                if (member == self.paths.end()) return false;
                self.asset = read(member->second);
                *output = {self.asset.data(), self.asset.size()};
                return true;
            },
            descriptor.data(), header.data(), tiles.data(), sound.data(), 0x400,
        };
    }

    XtrTrackDecodeResult decode(const Bytes& data) {
        XtrTrackStream stream{data.data(), data.size(), 12};
        auto context = decoder();
        return xtr_decode_track_chunks(&context, &stream);
    }

    void index() {
        auto context = decoder();
        if (!xtr_resolve_track_objects(&context))
            throw std::runtime_error("invalid object references in bundled course");
        if (xtr_index_track_walls(&context) != XTR_TRACK_DECODED)
            throw std::runtime_error("could not index walls in bundled course");
    }

    void load_tiles() {
        const auto base = be32(descriptor.data() + 0x5c) - 0x200;
        const auto ids = allocations.at(base);
        const auto default_id = be32(descriptor.data() + 0x112);
        auto context = decoder();
        if (xtr_load_track_tiles(&context) != XTR_TRACK_DECODED)
            throw std::runtime_error("course did not load its bundled chunky tile banks");
        const auto& lookup = allocations.at(be32(descriptor.data() + 0x6c));
        const auto& map = allocations.at(base);
        const auto tile_pointer = [&](unsigned tile) { return be32(&lookup.at(tile * 4)); };
        for (std::size_t offset = 0; offset < ids.size(); offset += 4)
            if (be32(map.data() + offset) != tile_pointer(be32(ids.data() + offset)))
                throw std::runtime_error("course tile was not relocated");
        if (be32(descriptor.data() + 0x112) != tile_pointer(default_id))
            throw std::runtime_error("default tile was not relocated");
        for (unsigned slot = 0; slot < 7; ++slot) {
            const auto bank = be32(descriptor.data() + 0x152 + slot * 4u);
            const unsigned first = slot < 5 ? slot * 20u : 128u + (slot - 5u) * 20u;
            if (tile_pointer(first) != bank || tile_pointer(first + 19) != bank + 0x10003)
                throw std::runtime_error("incorrect tile bank or byte lane");
            if (bank && allocations.at(bank).size() != XTR_TRACK_TILE_BANK_BYTES)
                throw std::runtime_error("incorrect chunky tile bank size");
        }
    }

    void check(const Bytes& data) const {
        // The bundled courses start with XHDR, TRAK, SURF in that order.
        constexpr unsigned tile_start = 12 + 8 + XTR_TRACK_HEADER_BYTES + 8;
        const auto& map = allocations.at(be32(descriptor.data() + 0x5c) - 0x200);
        const auto filler = std::uint32_t(header[0x20]) << 8 | header[0x21];
        const auto expanded = XTR_TRACK_TILE_COUNT * 4u;
        if (be32(map.data()) != filler || be32(map.data() + 0x200 + expanded) != filler)
            throw std::runtime_error("incorrect tile margin");
        for (unsigned i = 0; i < XTR_TRACK_TILE_COUNT; ++i)
            if (be32(map.data() + 0x200 + i * 4u) != data.at(tile_start + i))
                throw std::runtime_error("incorrect expanded tile");
        const auto& surface = allocations.at(be32(descriptor.data() + 0x64));
        if (!std::equal(surface.begin(), surface.end(), data.begin() + tile_start + XTR_TRACK_TILE_COUNT + 8))
            throw std::runtime_error("incorrect surface map");
        const auto& raw = allocations.at(be32(descriptor.data() + 0x70));
        const auto& columns = allocations.at(be32(descriptor.data() + 0x74));
        for (unsigned x = 0; x < 720; ++x)
            for (unsigned y = 0; y < 30; ++y)
                if (raw.at(y * 720 + x) != columns.at(x * 30 + y))
                    throw std::runtime_error("incorrect background orientation");
    }

    void release() {
        xtr_release_track_chunks(descriptor.data(), 0x400, [](void* context, std::uint32_t address, std::uint32_t size) {
            auto& live = static_cast<Track*>(context)->allocations;
            const auto item = live.find(address);
            if (item == live.end() || item->second.size() != size)
                throw std::runtime_error("course released the wrong allocation");
            live.erase(item);
        }, this);
        if (!allocations.empty()) throw std::runtime_error("course left a decoded buffer allocated");
    }
};

void check_wall_slots(const std::map<std::string, fs::path>& paths) {
    Track course{paths};
    auto context = course.decoder();
    constexpr unsigned count = 21;
    const auto address = context.allocate(context.context, count * 16);
    put32(course.descriptor.data() + 0xb6, address);
    put32(course.descriptor.data() + 0x16e, count);
    auto& walls = course.allocations.at(address);
    const auto wall = [&](unsigned i, unsigned x0, unsigned z0, unsigned x1, unsigned z1) {
        auto* p = walls.data() + i * 16;
        put16(p, x0);
        put16(p + 2, z0 + 1024);
        put16(p + 4, x1);
        put16(p + 6, z1 + 1024);
    };
    wall(0, 0, 0, 256, 0);   // The endpoint's next cell is excluded.
    wall(1, 8, 512, 8, 0);   // Steep and reverse, including its starting cell.
    wall(2, 256, 0, 256, 0); // A degenerate wall gets one sample.
    for (unsigned i = 3; i < count; ++i)
        wall(i, 768, 512, 769, 513);
    if (xtr_index_track_walls(&context) != XTR_TRACK_DECODED)
        throw std::runtime_error("could not index the wall-grid fixture");
    const auto& grid = course.allocations.at(be32(course.descriptor.data() + 0x60));
    if (grid[0] != 0 || grid[1] != 1 || grid[2] != 0xff ||
        grid[16] != 2 || grid[17] != 0xff || grid[32 * 16] != 1 || grid[64 * 16] != 1)
        throw std::runtime_error("wall grid lost an endpoint or a cell transition");
    for (unsigned slot = 0; slot < 16; ++slot)
        if (grid[(64 + 3) * 16 + slot] != 3 + slot)
            throw std::runtime_error("a full cell lost the original wall order");
    course.release();
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected the bundled XTR asset root");
    const fs::path assets(argv[1]);
    std::map<std::string, fs::path> paths;
    for (const auto* directory : {"Backgrounds", "Objects", "Tiles"})
        for (const auto& entry : fs::directory_iterator(assets / directory))
            if (entry.is_regular_file()) paths.emplace(lower(entry.path().lexically_relative(assets).generic_string()), entry.path());

    check_wall_slots(paths);
    unsigned tested = 0;
    for (const auto& entry : fs::directory_iterator(assets / "Tracks")) {
        if (!entry.is_regular_file() || lower(entry.path().extension().string()) != ".trk") continue;
        try {
            auto data = read(entry.path());
            Track track{paths};
            if (const auto result = track.decode(data); result != XTR_TRACK_DECODED)
                throw std::runtime_error("decode returned " + std::to_string(result));
            track.check(data);
            track.index();
            track.load_tiles();
            track.release();
            data.resize(12 + 8 + XTR_TRACK_HEADER_BYTES - 1);
            if (Track{paths}.decode(data) != XTR_TRACK_SHORT_READ)
                throw std::runtime_error("truncated XHDR was accepted");
            ++tested;
        } catch (const std::exception& error) {
            throw std::runtime_error(entry.path().filename().string() + ": " + error.what());
        }
    }
    if (!tested) throw std::runtime_error("No bundled XTR tracks were tested");
    std::cout << tested << " bundled tracks decoded, indexed and released\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
