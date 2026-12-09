#include "blocks.hpp"
#include "cup_flow.h"
#include "finish_screen.h"
#include "menu_panels.h"
#include "menu_text.h"
#include "native_frame_oracle.hpp"
#include "program_image.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stop = 0x15000, display = 0x876418;
constexpr u32 primary = 0x878b32, secondary = 0x878b36, cooldown = 0x878b30;
constexpr u32 exec = 0x16000, library = 0x17000;
constexpr std::array<u32, 3> entries{0x8734e0, 0x873b4c, 0x873c68};
constexpr std::array<u32, 3> waits{0x8734e4, 0x873c08, 0x873ce0};

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    XtrMenuMemory memory{&ram, [](void* context, u32 addr, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(context);
        auto* first = ram.host_ptr(addr);
        require(first && ram.host_ptr(addr + size - 1) == first + size - 1, "Invalid ending oracle span");
        return first;
    }};
    M68kState cpu{};
    std::array<u32, 4> caption{};
    unsigned place = 0;

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
    }

    void reset(XtrFinishScreen screen, unsigned humans, bool held) {
        cpu = {};
        cpu.pc = entries[screen];
        cpu.a[7] = 0x15800;
        cpu.a[6] = 0xdff000;
        runtime.push32(cpu, stop);
        caption = {};
        place = 0;
        ram.write32(4, exec);
        ram.write32(0x8785d0, library);
        ram.write8(0x87645e, 0);
        ram.write32(0x8767aa, 0);
        ram.write32(0x8765b0, 0);
        ram.write32(display, 0x1234);
        ram.write16(0x876894, 7);
        ram.write32(0x87645a, 0x1234);
        ram.write8(0x8768c7, 0);
        ram.write8(0x877a51, 0x33);
        ram.write8(0x877a52, held ? 0xff : 0);
        ram.write8(0x8784e0, 0x33);
        ram.write8(0x8784e1, held ? 0xff : 0);
        for (unsigned i = 0; i < 3; ++i) {
            ram.write32(0x878314 + 4 * i, 0x18500 + 2 * i);
            ram.write16(0x18500 + 2 * i, (humans >> i) & 1);
        }
    }

    void step() {
        switch (cpu.pc) {
        // These barriers replace the beam waits and copper writes only.
        case 0x873676: cpu.pc = 0x87368a; return;
        case 0x87369a: cpu.pc = 0x8736ae; return;
        case 0x873b4c: cpu.pc = 0x873b60; return;
        case 0x873bc8: cpu.pc = 0x873bdc; return;
        case 0x873c14: cpu.pc = 0x873c28; return;
        case 0x873c68: cpu.pc = 0x873c7c; return;
        case 0x873cb6: cpu.pc = 0x873cca; return;
        case 0x873cec: cpu.pc = 0x873d00; return;
        // The fixture supplies a pre-sorted roster. Record the original draw
        // commands but leave asset I/O, screens, and music to the integration tests.
        case 0x873728: place = cpu.d[0]; break;
        case 0x87b570: caption = {cpu.a[0], u16(cpu.d[0]), u16(cpu.d[1]), u16(cpu.d[2])}; break;
        case 0x86cf84: cpu.d[0] = 0x20000; cpu.d[1] = 0x2000; break;
        case 0x86c65a: case 0x86c674: case 0x86d396: case 0x87309a: case 0x8734f6: case 0x873588:
        case 0x87436c: case 0x8743a2: case 0x8743d6: case 0x87452e: case 0x874582: case 0x87b6e2:
        case exec - 0xd2: case exec - 0x27c: case library - 0x4e:
            break;
        default: runtime.step_block(cpu); return;
        }
        cpu.pc = runtime.pop32(cpu);
    }

    u32 next(u32 target, u32 alternate1 = stop, u32 alternate2 = stop) {
        for (unsigned i = 0; i < 1000; ++i) {
            step();
            if (cpu.pc == target || cpu.pc == alternate1 || cpu.pc == alternate2 || cpu.pc == stop) return cpu.pc;
        }
        throw std::runtime_error("Original finish screen did not reach its input boundary");
    }
};

void verify_cup_gate(Fixture& original) {
    constexpr u32 preferences = 0x8785f2, course = 0x18500, roster = 0x882d6c;
    unsigned checked = 0;
    for (unsigned kind : {0u, 1u, 2u}) for (unsigned preset : {0u, 1u, 2u})
        for (bool unrestricted : {false, true}) for (unsigned eligible : {0u, 1u, 8u}) {
            std::array<XtrCupScore, XTR_CUP_FIELD_SIZE> scores{};
            for (unsigned i = 0; i < scores.size(); ++i) {
                scores[i].human = i == 0 || i + 1 == eligible;
                scores[i].has_lost = i + 1 != eligible;
                original.ram.write16(roster + i * 0x22, scores[i].human);
                original.ram.write8(roster + i * 0x22 + 0x19, scores[i].has_lost ? 0xff : 0);
            }
            original.ram.write32(0x878556, course);
            original.ram.write16(course + 0x20, kind);
            original.ram.write16(preferences + 2, preset);
            original.ram.write8(preferences + 0x68, unrestricted ? 0xff : 0);
            original.cpu.pc = 0x873a50;
            const u32 branch = original.next(0x873a98, 0x873a94, 0x873b2a);
            const auto expected = branch == 0x873a98 ? XTR_CUP_PREVIEW :
                                  branch == 0x873a94 ? XTR_CUP_BONUS_INTRO : XTR_CUP_SKIP_COURSE;
            require(xtr_cup_intro(kind, preset, unrestricted, scores.data()) == expected,
                    "Cup bonus entrance differs from the original");
            ++checked;
        }
    std::printf("%u Cup bonus entrance decisions matched original code\n", checked);
}

void compare_state(const Fixture& original, const Fixture& native) {
    for (const auto [address, size] : std::array<std::array<u32, 2>, 6>{{
             {display, 4}, {0x876894, 2}, {0x87645a, 4}, {0x8768c7, 1}, {0x877a51, 2}, {0x8784e0, 2},
         }}) {
        for (u32 i = 0; i < size; ++i) {
            if (original.ram.peek8(address + i) == native.ram.peek8(address + i)) continue;
            std::fprintf(stderr, "Ending state diverged at %06x\n", address + i);
            throw std::runtime_error("Ending state differs from the original");
        }
    }
}

void verify(Fixture& original, Fixture& native) {
    unsigned screens = 0, polls = 0;
    const XtrMenuPanelHost host{native.memory, &native,
        [](void*, u32 entry) {
            require(entry == 0x86c65a || entry == 0x86c674 || entry == 0x87309a, "Unexpected finish host call");
        },
        [](void* context, XtrMenuPanelArt art, unsigned variant) {
            if (art == XTR_PANEL_AWARD_PLACE) static_cast<Fixture*>(context)->place = variant;
        },
        [](void* context, XtrPreviewLine line) {
            auto& f = *static_cast<Fixture*>(context);
            u32 length;
            require(xtr_menu_text_length(f.memory, line.text, &length), "Invalid ending caption");
            f.caption = {line.text, line.centered ? (32u - length) / 2 : line.column, line.row, line.style};
        }, nullptr, nullptr,
    };
    for (const auto screen : {XTR_FINISH_AWARD, XTR_FINISH_UNQUALIFIED, XTR_FINISH_BONUS}) {
        for (unsigned humans = 0; humans < 8; ++humans) for (bool held : {false, true}) {
            original.reset(screen, humans, held);
            native.reset(screen, humans, held);
            original.next(waits[screen]);
            XtrMenuPanels panels{};
            auto tick = [&] {
                const auto fault = run_native_frame(native.cpu, [&](auto* frame) {
                    return xtr_menu_panel_step(&panels, frame, &host);
                });
                require(!fault.reason, "C ending panel failed");
            };
            tick();
            require(original.cpu.pc == waits[screen], "Original display did not wait for input");
            require(xtr_menu_panel_waiting(native.cpu.pc), "C display did not yield for input");
            require(original.place == native.place, "Original award place differs");
            require(original.caption == native.caption, "Original ending caption differs");
            compare_state(original, native);
            ++screens;

            // A cooldown blocks both ports. After a release, either port may
            // confirm. Include unrelated bits so a non-Fire press cannot exit.
            for (const auto [delay, p1, p2] : std::array<std::array<u32, 3>, 4>{{
                    {1, 16, 16}, {2, 0, 0}, {0, 1, 2}, {0, held ? 16u : 4u, held ? 8u : 16u},
                }}) {
                for (auto* fixture : {&original, &native}) {
                    fixture->ram.write16(cooldown, u16(delay));
                    fixture->ram.write32(primary, p1);
                    fixture->ram.write32(secondary, p2);
                }
                original.next(waits[screen]);
                tick();
                require((native.cpu.pc == stop) == (original.cpu.pc == stop), "Original confirmation differs");
                require(native.cpu.a[7] == original.cpu.a[7], "Original ending stack differs");
                compare_state(original, native);
                ++polls;
            }
            require(original.cpu.pc == stop, "Original finish screen never returned");
        }
    }
    std::printf("%u finish screen entries and %u modal polls matched original code\n", screens, polls);
}
}

int main(int argc, char** argv) {
    try {
        require(argc == 2, "Supply FrontEnd.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        verify(original, native);
        verify_cup_gate(original);
        return 0;
    } catch (const FatalError& error) {
        std::fprintf(stderr, "%s at %06x\n", error.reason, error.address);
    } catch (const GuestFault& error) {
        std::fprintf(stderr, "Guest fault %u at %06x\n", unsigned(error.vector), error.address);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
