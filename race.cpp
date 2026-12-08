#include "blocks.hpp"
#include "chunky.hpp"
#include "program_image.hpp"
#include "race_ports.hpp"
#include "race_view.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

#if XTR_WITH_SDL
#include <SDL.h>
#endif

namespace {
using namespace arecomp;
namespace fs = std::filesystem;

std::vector<u8> read_file(const fs::path& path, std::size_t size) {
    std::ifstream file(path, std::ios::binary);
    std::vector<u8> bytes{std::istreambuf_iterator<char>(file), {}};
    if (bytes.size() != size)
        throw std::runtime_error("Unexpected size for " + path.string());
    return bytes;
}

u32 be32(const u8* p) {
    return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | u32(p[3]);
}

constexpr u32 publish = xtr::race_publish;
constexpr u32 wait_for_frame = 0x91cc2c;
constexpr u32 tick_begin = 0x91d144;
constexpr u32 tick_end = 0x91d43c;

struct Race {
    GuestMemory ram{0xffffffff};
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    M68kState cpu{};
    xtr::Palette palette{};
    xtr::IndexedRoad road{};
    xtr::Screen screen{};
    std::vector<u8> overlays;
    unsigned published = 0;
    xtr::RaceInput input;

    explicit Race(const fs::path& path) {
        ram.set_strict_unmapped(true);
        for (auto [base, size, name] : {
                 MemoryImage{0, 0x200000, "chip-0.bin"},
                 MemoryImage{0x200000, 0x800000, "fast-0.bin"}}) {
            auto bytes = read_file(path / name, size);
            ram.add_ram(base, size, RegionKind::Fast);
            if (!ram.load(base, bytes.data(), bytes.size()))
                throw std::runtime_error("Couldn't load race data");
        }
        const auto regs = read_file(path / "regs-0.bin", 18 * 4);
        for (unsigned i = 0; i < 8; ++i) {
            cpu.d[i] = be32(regs.data() + i * 4);
            cpu.a[i] = be32(regs.data() + (i + 8) * 4);
        }
        cpu.set_sr(static_cast<u16>(be32(regs.data() + 64)));
        cpu.pc = be32(regs.data() + 68);
        if (cpu.pc != publish || !cpu.s)
            throw std::runtime_error("Not an XTR Road Circuit publication seed");
        const auto colours = read_file(path / "palette-0.bin", 256 * 3);
        for (unsigned i = 0; i < 256; ++i)
            palette[i] = u32(colours[i * 3]) << 16 | u32(colours[i * 3 + 1]) << 8 |
                         colours[i * 3 + 2];
        overlays = read_file(path / "overlay.bin", xtr::overlay_size);
        generated::install_blocks(runtime.blocks());
    }

    void run_to(u32 pc) {
        for (unsigned instructions = 0; cpu.pc != pc; ++instructions) {
            if (instructions == 1000000)
                throw FatalError{"instruction budget while advancing race", cpu.pc};
            if (!host_boundary())
                runtime.step_block(cpu);
        }
    }

    void finish_frame() {
        if (cpu.pc != publish)
            throw FatalError{"XTR Frame is not at the publication boundary", cpu.pc};
        const u32 buffer = ram.read32(0x902344);
        road = xtr::read_live_road(ram);
        constexpr u32 player = 0x8e16da;
        xtr::compose(screen, road, palette, xtr::OverlayArt(overlays.data(), overlays.size()),
                     {static_cast<std::int16_t>(ram.read16(player + 0x9a)),
                      static_cast<std::int16_t>(ram.read16(player + 0x9c)),
                      ram.read16(player + 0xaa), ram.read16(player + 0xa2)});
        // The original caller consumes the ready flag, next draw-buffer index
        // and pointer. There is no plane destination or Copper page to flip.
        const u16 drawn = ram.read16(0x902342);
        if (drawn >= 3) throw FatalError{"XTR draw-buffer index", buffer};
        const u16 next = drawn ? drawn - 1 : 2;
        ram.write16(0x902342, next);
        ram.write32(0x902344, ram.read32(0x902230 + 4u * next));
        cpu.a[6] = 0xdff000;
        cpu.pc = runtime.pop32(cpu);
        ++published;
    }

    void next_frame() {
        run_to(wait_for_frame);
        // The original skips rendering until the race's tick counter reaches
        // the configured cadence. Run the original game logic once per tick.
        const u16 cadence = ram.read16(0x8e14b4);
        if (!cadence || cadence > 50)
            throw FatalError{"invalid XTR frame cadence", wait_for_frame};
        for (unsigned i = 0; i < cadence; ++i) {
            const auto main = cpu;
            cpu.pc = tick_begin;
            cpu.a[6] = 0xdff000;
            run_to(tick_end);
            cpu = main;
        }
        run_to(publish);
    }

    void steer(bool left, bool right, bool up, bool down, bool trigger) {
        input.set(left, right, up, down, trigger);
    }

    unsigned cadence() const { return ram.peek16(0x8e14b4); }

private:
    struct MemoryImage { u32 base, size; const char* name; };

    bool host_boundary() {
        if (cpu.pc == 0x91d158) {
            // The seeded preview advances a full selected cadence in next_frame().
            ram.write16(0x8e14ae, ram.read16(0x8e14ae) + 1);
            cpu.pc = 0x91d15c;
            return true;
        }
        return xtr::race_port(runtime, cpu, palette, input);
    }
};

void dump_frame(const fs::path& dir, unsigned number, const Race& race) {
    fs::create_directories(dir);
    const auto stem = std::to_string(number);
    std::ofstream indices(dir / (stem + ".idx"), std::ios::binary);
    indices.write(reinterpret_cast<const char*>(race.road.data()), race.road.size());
    std::ofstream image(dir / (stem + ".ppm"), std::ios::binary);
    image << "P6\n" << xtr::width << ' ' << xtr::screen_height << "\n255\n";
    for (const u32 rgb : race.screen) {
        const char pixel[]{static_cast<char>(rgb >> 16), static_cast<char>(rgb >> 8),
                           static_cast<char>(rgb)};
        image.write(pixel, sizeof pixel);
    }
    if (!image || !indices) throw std::runtime_error("Couldn't write chunky frame");
}

#if XTR_WITH_SDL
std::runtime_error sdl_error(const char* message) {
    return std::runtime_error(std::string(message) + " - " + SDL_GetError());
}

unsigned play(Race& race, unsigned limit) {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) throw sdl_error("SDL init");
    struct Quit { ~Quit() { SDL_Quit(); } } quit;
    using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
    using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    Window window(SDL_CreateWindow("XTR Road Circuit 1 | Arrows to drive | Esc to quit",
                                  SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  xtr::width * 3, xtr::screen_height * 3,
                                  SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI),
                  SDL_DestroyWindow);
    if (!window) throw sdl_error("Create race window");
    SDL_SetWindowMinimumSize(window.get(), xtr::width, xtr::screen_height);
    Renderer renderer(SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_ACCELERATED),
                      SDL_DestroyRenderer);
    if (!renderer) renderer.reset(SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_SOFTWARE));
    if (!renderer ||
        SDL_RenderSetLogicalSize(renderer.get(), xtr::width, xtr::screen_height) != 0 ||
        SDL_RenderSetIntegerScale(renderer.get(), SDL_TRUE) != 0)
        throw sdl_error("Create pixel-perfect renderer");
    Texture texture(SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING, xtr::width, xtr::screen_height),
                    SDL_DestroyTexture);
    if (!texture) throw sdl_error("Create chunky texture");
    unsigned frames = 0;
    auto deadline = SDL_GetTicks64();
    SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
    bool playing = true;
    while (playing && (!limit || frames < limit)) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT ||
                (event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_ESCAPE))
                playing = false;
        }
        if (!playing) break;
        const auto now = SDL_GetTicks64();
        if (now < deadline) {
            SDL_Delay(static_cast<Uint32>(std::min<Uint64>(deadline - now, 2)));
            continue;
        }
        const auto* keys = SDL_GetKeyboardState(nullptr);
        race.steer(keys[SDL_SCANCODE_LEFT], keys[SDL_SCANCODE_RIGHT],
                   keys[SDL_SCANCODE_UP], keys[SDL_SCANCODE_DOWN], keys[SDL_SCANCODE_SPACE]);
        if (frames) race.next_frame();
        race.finish_frame();
        if (SDL_UpdateTexture(texture.get(), nullptr, race.screen.data(),
                              xtr::width * sizeof(u32)) != 0 ||
            SDL_RenderClear(renderer.get()) != 0 ||
            SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr) != 0)
            throw sdl_error("Present chunky race frame");
        SDL_RenderPresent(renderer.get());
        ++frames;
        deadline = std::max(deadline + 20 * race.cadence(), now);
    }
    return frames;
}
#endif

void check_program(const fs::path& path) {
    const auto size = fs::file_size(path);
    if (!size || size > 0xa00000)
        throw std::runtime_error("Unexpected XTR program file size");
    const auto bytes = read_file(path, static_cast<std::size_t>(size));
    const xtr::ProgramImage image(bytes);
    GuestMemory ram;
    ram.set_strict_unmapped(true);
    ram.add_ram(0, 0x200000, RegionKind::Fast);
    ram.add_ram(0x200000, 0x800000, RegionKind::Fast);
    image.install(ram);
    image.verify(ram);
    std::printf("Loaded %zu verified XTR Hunks from disk, entry $%06x\n",
                image.hunk_count(), image.entry());
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--check-program") {
            check_program(argv[2]);
            return 0;
        }
        const bool windowed = argc == 1 || std::string_view(argv[1]) == "--window";
        fs::path data;
        unsigned frames = 0;
        if (windowed) {
#if XTR_WITH_SDL
            if (argc > 4) throw std::runtime_error("Usage: xtr_race --window [SEED [FRAMES]]");
            if (argc == 4) frames = std::stoul(argv[3]);
            if (argc >= 3 && std::string_view(argv[2]) != "-") {
                data = argv[2];
            } else {
                const std::unique_ptr<char, decltype(&SDL_free)> base(SDL_GetBasePath(), SDL_free);
                if (!base) throw sdl_error("Locate race assets");
                data = fs::path(base.get()) / "data";
            }
#else
            throw std::runtime_error("This executable was built without SDL");
#endif
        } else {
            if (argc > 5) throw std::runtime_error(
                "Usage: xtr_race SEED_DIRECTORY [FRAMES [OUTPUT_DIRECTORY [drive]]]");
            data = argv[1];
            frames = argc >= 3 ? std::stoul(argv[2]) : 1;
            if (!frames || (argc == 5 && std::string_view(argv[4]) != "drive"))
                throw std::runtime_error("Expected positive frame count and optional 'drive'");
        }
        Race race{data};
        try {
            unsigned completed = 0;
#if XTR_WITH_SDL
            if (windowed)
                completed = play(race, frames);
            else
#endif
            for (unsigned i = 0; i < frames; ++i) {
                if (argc == 5)
                    race.steer(i >= 5 && i < 14, i >= 23 && i < 30, i < 38, false, false);
                if (i) race.next_frame();
                race.finish_frame();
                if (argc >= 4 && std::string_view(argv[3]) != "-") dump_frame(argv[3], i, race);
                ++completed;
            }
            std::printf("%u chunky frames, %llu translated blocks, %llu interpreter fallbacks\n",
                        completed, static_cast<unsigned long long>(race.runtime.stats().blocks_executed),
                        static_cast<unsigned long long>(race.runtime.stats().interpreter_fallbacks));
        } catch (const FatalError& error) {
            std::fprintf(stderr, "%s at $%08x, race PC $%08x, after %u published frames\n",
                         error.reason, error.address, race.cpu.pc, race.published);
            return 1;
        } catch (const GuestFault& fault) {
            std::fprintf(stderr, "Unmapped or invalid %s at $%08x, race PC $%08x, after %u published frames\n",
                         fault.read ? "read" : "write", fault.address, race.cpu.pc, race.published);
            return 1;
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
