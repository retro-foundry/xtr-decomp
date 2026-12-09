#include "course_service.h"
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
#include <string_view>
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

unsigned be16(const std::uint8_t* p) { return unsigned(p[0]) << 8 | p[1]; }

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

    void load(const Bytes& data) {
        auto context = decoder();
        if (xtr_load_track_file(&context, {data.data(), data.size()}) != XTR_COURSE_OK)
            throw std::runtime_error("could not load or index bundled course");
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
            const auto footprint = [](std::size_t bytes) { return (bytes + 7u) & ~std::size_t(7); };
            if (item == live.end() || footprint(item->second.size()) != footprint(size))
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

void check_sound_bank(const fs::path& assets, const std::map<std::string, fs::path>& paths) {
    const auto data = read(assets / "Sounds/default.Sfx");
    const auto load = [](Track& course, const Bytes& file) {
        auto context = course.decoder();
        return xtr_load_track_sound(&context, {file.data(), file.size()}, [](void* ctx, std::uint32_t size) {
            return static_cast<Track*>(ctx)->decoder().allocate(ctx, size);
        });
    };
    Track course{paths};
    if (load(course, data) != XTR_COURSE_OK)
        throw std::runtime_error("bundled sound bank did not load");
    const auto body = be32(course.descriptor.data() + 0x14a);
    const auto& samples = course.allocations.at(body);
    const auto& slots = course.allocations.at(be32(course.descriptor.data() + 0x14e));
    const auto size = be32(data.data() + 186);
    Bytes expected(data.begin() + 190, data.end());
    expected.resize(size + 2);
    if (be32(slots.data()) != body + size || be16(slots.data() + 4) != 1 || slots[10] ||
        slots.size() != 360 || samples.size() != size + 2)
        throw std::runtime_error("incorrect silence record or sound bank dimensions");
    unsigned offset = 0;
    for (unsigned i = 1; i < 30; ++i) {
        const auto* record = slots.data() + i * 12;
        const auto* source = data.data() + 8 + (i - 1) * 6;
        const unsigned length = be16(source);
        if (be32(record) != body + offset || be16(record + 4) != (length + 1) / 2 ||
            !std::equal(source + 2, source + 6, record + 6) ||
            record[10] != (i == 1 ? 0x91 : i == 2 ? 0x21 : 9))
            throw std::runtime_error("incorrect relocated sound record");
        expected.at(offset) = expected.at(offset + 1) = 0;
        offset += length;
    }
    if (expected != samples)
        throw std::runtime_error("sound sample body disagrees with original clear-word boundaries");
    course.release();

    Bytes truncated(data.begin(), data.begin() + 189);
    if (load(course, truncated) != XTR_COURSE_BAD_DATA)
        throw std::runtime_error("sound loader accepted a truncated BODY header");
    course.release();
}

struct ServiceTrack {
    static constexpr std::uint32_t name_address = 0x20000, stack = 0x15000, resume = 0x17100;
    Track track;
    std::array<std::uint8_t, 0x600> library{};
    std::array<std::uint8_t, 96> name{};
    std::array<std::uint8_t, 4> continuation{};
    std::array<Bytes, 2> assets;
    std::vector<XtrCoursePool> requests;
    std::string main_path;
    unsigned fail_at = 0;

    explicit ServiceTrack(const std::map<std::string, fs::path>& paths) : track{paths} {
        track.next = 0x200000;
        put32(continuation.data(), resume);
    }

    XtrCourseService service() {
        return {{this, [](void* raw, std::uint32_t address, std::uint32_t size) -> std::uint8_t* {
            auto& self = *static_cast<ServiceTrack*>(raw);
            const auto in = [=](std::uint32_t base, std::size_t length) {
                return address >= base && std::uint64_t(address - base) + size <= length;
            };
            if (in(XTR_RACING_LIBRARY, self.library.size())) return self.library.data() + (address - XTR_RACING_LIBRARY);
            if (in(name_address, self.name.size())) return self.name.data() + (address - name_address);
            if (in(stack, self.continuation.size())) return self.continuation.data() + (address - stack);
            return self.track.decoder().memory(&self.track, address, size);
        }}, this,
        [](void* raw, std::uint32_t bytes, XtrCoursePool pool) {
            auto& self = *static_cast<ServiceTrack*>(raw);
            self.requests.push_back(pool);
            if (self.requests.size() == self.fail_at) return std::uint32_t{0};
            return self.track.decoder().allocate(&self.track, bytes);
        },
        [](void* raw, XtrCallbackState* frame, std::uint32_t address, std::uint32_t bytes) {
            auto& live = static_cast<ServiceTrack*>(raw)->track.allocations;
            const auto found = live.find(address);
            if (found == live.end() || ((found->second.size() + 7) & ~std::size_t(7)) != ((bytes + 7) & ~std::size_t(7)))
                throw std::runtime_error("course service released the wrong allocation");
            live.erase(found);
            // The DOS allocation shim mutates its frame. Scratch frees
            // must not overwrite the caller's flags or registers.
            frame->a[1] = address;
            frame->d[0] = bytes;
            frame->x = 0;
        },
        [](void* raw, XtrCourseAssetSlot slot, const char* path, XtrTrackAsset* asset) {
            auto& self = *static_cast<ServiceTrack*>(raw);
            if (slot == XTR_COURSE_MAIN_ASSET) self.main_path = path;
            const auto match = self.track.paths.find(lower(path));
            if (match == self.track.paths.end()) return false;
            auto& buffer = self.assets[slot];
            buffer = read(match->second);
            *asset = {buffer.data(), buffer.size()};
            return true;
        }, nullptr};
    }

    void set_name(std::string_view value) {
        if (value.size() >= name.size()) throw std::runtime_error("name exceeds authored capacity");
        name.fill(0);
        std::copy(value.begin(), value.end(), name.begin());
    }

    XtrCallbackState invoke(std::uint32_t pc, std::uint32_t a0 = name_address, std::uint32_t d0 = 0) {
        XtrCallbackState f{};
        f.pc = pc;
        f.a[0] = a0;
        f.a[7] = stack;
        f.a[6] = XTR_RACING_LIBRARY;
        f.d[0] = d0;
        f.x = 1;
        const auto host = service();
        const auto fault = xtr_course_service_step(&f, &host);
        if (fault.reason) throw std::runtime_error(fault.reason);
        if (f.pc != resume || f.a[7] != stack + 4)
            throw std::runtime_error("course service did not return to its packed continuation");
        return f;
    }

    std::uint32_t status() const { return be32(library.data() + 0x35c); }
    std::uint32_t descriptor() const { return be32(library.data() + 0x518); }
};

void check_service_course(ServiceTrack& c, std::string_view filename) {
    c.set_name(filename);
    const auto opened = c.invoke(XTR_COURSE_OPEN, ServiceTrack::name_address, 2);
    const auto descriptor = c.descriptor();
    if (!descriptor || opened.d[0] != descriptor || c.status() != XTR_COURSE_OK ||
        !opened.x || opened.z || c.main_path != std::string("Tracks/") + std::string(filename) ||
        be32(c.library.data() + 0x51c) != 0x400 ||
        c.requests.size() < 3 || c.requests[0] != XTR_COURSE_FAST ||
        c.requests[1] != XTR_COURSE_REVERSE_FAST || c.requests[2] != XTR_COURSE_FAST)
        throw std::runtime_error("wrong track path, pool, flags or descriptor publication");
    const auto& saved = c.track.allocations.at(descriptor);
    if (!be32(saved.data() + 0x5c) || !be32(saved.data() + 0x64) ||
        !be32(saved.data() + 0x60) || !be32(saved.data() + 0x78))
        throw std::runtime_error("course service did not populate its decoded pointers");
    if (c.invoke(XTR_COURSE_LOAD_TILES).d[0] != 1 || !be32(saved.data() + 0x6c))
        throw std::runtime_error("course service did not relocate the map to chunky tile banks");
    const auto kept = c.track.allocations.size();
    c.invoke(XTR_COURSE_CLOSE, descriptor + 4);
    if (c.track.allocations.size() != kept || c.descriptor() != descriptor)
        throw std::runtime_error("wrong close handle released the live course");
}

void check_service_errors(const std::map<std::string, fs::path>& paths) {
    for (const unsigned fail_at : {0u, 1u, 2u, 3u}) {
        ServiceTrack c{paths};
        c.fail_at = fail_at;
        c.set_name(fail_at ? "Road_Circuit_1" : "no-such-course");
        const auto result = c.invoke(XTR_COURSE_OPEN, ServiceTrack::name_address, 10);
        if (result.d[0] || !result.z || c.descriptor() || !c.track.allocations.empty() ||
            c.status() != (fail_at == 1 ? XTR_COURSE_NO_MEMORY : XTR_COURSE_MISSING))
            throw std::runtime_error("missing course or failed allocation leaked a resource");
        if (fail_at > 1 && c.main_path != "Tracks/Road_Circuit_1.trk")
            throw std::runtime_error("course extension was not appended");
    }
    ServiceTrack c{paths};
    const auto empty = c.invoke(XTR_COURSE_OPEN, 0);
    if (empty.d[0] || c.status() != XTR_COURSE_MISSING || !c.requests.empty())
        throw std::runtime_error("an empty course name allocated memory");
    check_service_course(c, "Road_Circuit_1.Trk");
    c.set_name("not-a-sound-bank");
    auto sound = c.invoke(XTR_COURSE_LOAD_SOUND);
    if (sound.d[0] || sound.a[6] != XTR_EXEC_BASE || c.status() != XTR_COURSE_RESOURCE_MISSING)
        throw std::runtime_error("missing sound did not report the resource status");
    c.invoke(XTR_COURSE_CLOSE, c.descriptor());
    if (!c.track.allocations.empty() || c.descriptor())
        throw std::runtime_error("sound load failure prevented course cleanup");
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected the bundled XTR asset root");
    const fs::path assets(argv[1]);
    std::map<std::string, fs::path> paths;
    for (const auto* directory : {"Backgrounds", "Objects", "Tiles", "Tracks", "Sounds"})
        for (const auto& entry : fs::directory_iterator(assets / directory))
            if (entry.is_regular_file()) paths.emplace(lower(entry.path().lexically_relative(assets).generic_string()), entry.path());

    check_wall_slots(paths);
    check_sound_bank(assets, paths);
    check_service_errors(paths);
    {
        Track course{paths};
        auto decoder = course.decoder();
        constexpr std::uint8_t wrong_type[]{'F', 'O', 'R', 'M', 0, 0, 0, 4, 'I', 'L', 'B', 'M'};
        if (xtr_load_track_file(&decoder, {wrong_type, sizeof wrong_type}) != XTR_COURSE_WRONG_FORMAT)
            throw std::runtime_error("track loader accepted a non-XTRK image");
    }
    unsigned tested = 0;
    for (const auto& entry : fs::directory_iterator(assets / "Tracks")) {
        if (!entry.is_regular_file() || lower(entry.path().extension().string()) != ".trk") continue;
        try {
            auto data = read(entry.path());
            Track track{paths};
            track.load(data);
            track.check(data);
            track.load_tiles();
            track.release();
            ServiceTrack service{paths};
            check_service_course(service, entry.path().filename().string());
            service.set_name("default");
            const auto sound = service.invoke(XTR_COURSE_LOAD_SOUND);
            if (sound.d[0] != 1 || !sound.x || sound.a[6] != XTR_EXEC_BASE || service.main_path != "Sounds/default.Sfx" ||
                service.requests.back() != XTR_COURSE_SAMPLES ||
                !be32(service.track.allocations.at(service.descriptor()).data() + 0x14e))
                throw std::runtime_error("course service did not stage the active sound bank");
            service.invoke(XTR_COURSE_CLOSE, service.descriptor());
            if (!service.track.allocations.empty() || service.descriptor())
                throw std::runtime_error("course service left live allocations on exit");
            data.resize(12 + 8 + XTR_TRACK_HEADER_BYTES - 1);
            if (Track{paths}.decode(data) != XTR_TRACK_SHORT_READ)
                throw std::runtime_error("truncated XHDR was accepted");
            ++tested;
        } catch (const std::exception& error) {
            throw std::runtime_error(entry.path().filename().string() + ": " + error.what());
        }
    }
    if (!tested) throw std::runtime_error("No bundled XTR tracks were tested");
    std::cout << tested << " bundled tracks decoded, indexed, loaded with sound and released via C\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
