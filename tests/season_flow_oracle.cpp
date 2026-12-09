#include "blocks.hpp"
#include "program_image.hpp"
#include "native_frame_oracle.hpp"
#include "competition_flow.h"
#include "post_race.h"
#include "season_flow.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {
using namespace arecomp;
constexpr u32 stop = 0x17100, league = 0x87c9b8, cups = 0x87e614;
constexpr u32 roster = XTR_SEASON_ROSTER, stride = XTR_SEASON_DRIVER_BYTES;
constexpr u32 grid = 0x878314, drivers = 0x883c3c, tuning = 44;
constexpr u32 adjustment = 0x876a76, money = 8;
using Text = std::tuple<std::string, u16, u16, u16>;

void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

struct Fixture {
    GuestMemory ram;
    Runtime runtime{ram, RuntimeConfig{.unknown_target = UnknownTargetPolicy::Fatal}};
    const XtrMenuMemory memory{&ram, [](void* p, u32 address, u32 size) {
        auto& ram = *static_cast<GuestMemory*>(p);
        auto* first = ram.host_ptr(address);
        check(first && ram.host_ptr(address + size - 1) == first + size - 1, "Invalid Season fixture memory");
        return first;
    }};
    std::vector<Text> lines;
    std::vector<u32> calls;

    Fixture(const xtr::ProgramImage& image, bool original) {
        ram.set_strict_unmapped(true);
        ram.add_ram(0, 0x200000, RegionKind::Fast);
        ram.add_ram(0x800000, 0x200000, RegionKind::Fast);
        image.install(ram);
        if (original) generated::install_blocks(runtime.blocks());
    }

    std::string read_name(u32 address) {
        std::string s;
        for (unsigned i = 0; i < 64; ++i) {
            const auto ch = ram.peek8(address + i);
            if (!ch) return s;
            s += static_cast<char>(ch);
        }
        throw std::runtime_error("Unterminated original Season text");
    }

    void put_name(u32 address, const std::string& value) {
        for (const char c : value) ram.write8(address++, static_cast<u8>(c));
        ram.write8(address, 0);
    }

    static void draw(void* context, XtrPreviewLine line) {
        auto& f = *static_cast<Fixture*>(context);
        auto s = f.read_name(line.text);
        const auto col = line.centered ? static_cast<u16>((32u - s.size()) / 2u) : line.column;
        f.lines.emplace_back(std::move(s), col, line.row, line.style);
    }

    M68kState start(u32 pc, u32 d0 = 0, u32 d1 = 0, u32 d2 = 0) {
        M68kState cpu{};
        cpu.pc = pc;
        cpu.a[7] = 0x15000;
        cpu.d[0] = d0;
        cpu.d[1] = d1;
        cpu.d[2] = d2;
        runtime.push32(cpu, stop);
        lines.clear();
        calls.clear();
        return cpu;
    }

    template <class End>
    void run(M68kState& cpu, End end, bool stub_details = false) {
        for (unsigned i = 0; i < 6000; ++i) {
            if (end(cpu.pc)) return;
            switch (cpu.pc) {
            case 0x87b570:
                lines.emplace_back(read_name(cpu.a[0]), static_cast<u16>(cpu.d[0]),
                                   static_cast<u16>(cpu.d[1]), static_cast<u16>(cpu.d[2]));
                break;
            case 0x87b5ce:
                lines.emplace_back(std::string(1, static_cast<char>(cpu.d[0])),
                                   static_cast<u16>(cpu.d[1]), static_cast<u16>(cpu.d[2]), 4);
                break;
            case 0x87b6e2: case 0x87309a: break; // Clear overlay, or keep the fixture's sorted roster.
            case 0x86e486: case 0x871844: case 0x86e4da: case 0x86e52a: case 0x86e590:
                calls.push_back(cpu.pc);
                break;
            case 0x8716ca:
                if (stub_details) {
                    calls.push_back(cpu.pc);
                    break;
                }
                [[fallthrough]];
            default: runtime.step_block(cpu); continue;
            }
            cpu.pc = runtime.pop32(cpu);
        }
        throw std::runtime_error("Original Season path did not return");
    }
};

void same(const Fixture& a, const Fixture& b, u32 address, unsigned size) {
    for (unsigned i = 0; i < size; ++i) {
        if (a.ram.peek8(address + i) == b.ram.peek8(address + i)) continue;
        std::fprintf(stderr, "Season RAM differs at %06x: expected %02x, got %02x\n", address + i,
                     a.ram.peek8(address + i), b.ram.peek8(address + i));
        throw std::runtime_error("Season bytes differ");
    }
}

void schedule(Fixture& a, Fixture& b) {
    constexpr u32 index = XTR_SEASON_SETTINGS + 0x62;
    unsigned count = 0;
    for (u16 season : {0, 1, 5}) {
        for (auto* f : {&a, &b}) {
            f->ram.write16(index, season);
            f->ram.write16(league + 0x4bAu * season + 0x20, 3);
            for (u16 cup = 0; cup < 3; ++cup) {
                f->ram.write16(league + 0x4bAu * season + 0x22 + 2u * cup, cup);
                f->ram.write16(cups + 0x2f2u * cup + 0x20, static_cast<u16>(2 + cup));
            }
        }
        auto a_cpu = a.start(0x873984);
        a.run(a_cpu, [](u32 pc) { return pc == stop; });
        auto b_cpu = b.start(0x873984);
        bool awaiting = false;
        const auto fault = run_native_frame(b_cpu, [&](auto* f) {
            return xtr_run_competition(f, b.memory, nullptr, &awaiting);
        });
        check(!fault.reason && b_cpu.pc == a_cpu.pc && b_cpu.a[7] == a_cpu.a[7] &&
              b_cpu.a[0] == a_cpu.a[0] && b_cpu.a[1] == a_cpu.a[1] && b_cpu.a[2] == a_cpu.a[2] &&
              b_cpu.d[0] == a_cpu.d[0] && b_cpu.ccr() == a_cpu.ccr(), "Live Season schedule handoff differs");
        same(a, b, XTR_SEASON_LEGS_LEFT, 16);
        for (bool bonus : {false, true})
            for (bool skipped : {false, true})
                for (u16 legs : {1, 2})
                    for (u16 rounds : {1, 2}) {
                        for (auto* f : {&a, &b}) {
                            f->ram.write16(XTR_SEASON_LEGS_LEFT, legs);
                            f->ram.write16(XTR_SEASON_ROUNDS_LEFT, rounds);
                            f->ram.write32(XTR_SEASON_LEG_LIST, league + 0x4bAu * season + 0x24);
                            f->ram.write32(XTR_SEASON_COURSE_LIST, cups + 0x22);
                            f->ram.write32(XTR_PREVIEW_COURSE, cups + 0x22);
                            f->ram.write16(XTR_SEASON_ROUND, 2);
                            f->ram.write16(XTR_SEASON_LEG, 1);
                        }
                        auto cpu = a.start(bonus ? 0x873eec : 0x873daa, skipped ? 0xff : 0);
                        const auto boundary = [](u32 pc) {
                            return pc == 0x87156a || pc == 0x873d38 || pc == 0x873ea2 || pc == 0x873e22 || pc == stop;
                        };
                        a.run(cpu, boundary);
                        const auto result = xtr_consume_season_round(b.memory, bonus, skipped);
                        check(result.garage == (cpu.pc == 0x87156a), "Garage handoff differs");
                        if (result.garage) {
                            same(a, b, XTR_SEASON_LEGS_LEFT, 24);
                            cpu.pc = a.runtime.pop32(cpu); // Same completed garage call.
                            a.run(cpu, boundary);
                        }
                        xtr_advance_season(b.memory, result.progress);
                        check(cpu.pc == (result.progress == XTR_SEASON_END ? (bonus ? stop : 0x873e22)
                                                                         : (bonus ? 0x873ea2 : 0x873d38)),
                              "Season course handoff differs");
                        same(a, b, XTR_SEASON_LEGS_LEFT, 24);
                        ++count;
                    }
    }
    std::printf("Three Season table loads and %u round/cup/bonus transitions matched\n", count);
}

void tune(Fixture& a, Fixture& b) {
    unsigned count = 0;
    for (u16 season : {0, 1})
        for (u16 leg : {0, 1, 5})
            for (u16 round : {0, 1, 8})
                for (unsigned humans : {0u, 1u, 3u, 8u}) {
                    for (auto* f : {&a, &b}) {
                        for (unsigned i = 0; i < 8; ++i) {
                            f->ram.write16(roster + i * stride, i < humans);
                            f->ram.write16(roster + i * stride + 2, static_cast<u16>((i * 3) & 7));
                            f->ram.write8(league + season * 0x4bAu + 0x3a + leg * 96u + round * 8u + i,
                                         static_cast<u8>((i + leg + round) % 10));
                        }
                        for (unsigned i = 0; i < 80 * tuning; ++i)
                            f->ram.write8(0x882e7c + i, static_cast<u8>(i * 17u + (i >> 3) + count));
                        for (unsigned i = 0; i < 8 * tuning; ++i)
                            f->ram.write8(drivers + i, 0x68);
                    }
                    auto cpu = a.start(0x8862fa, 0x12340000u | season, 0x43210000u | leg, 0x99880000u | round);
                    a.run(cpu, [](u32 pc) { return pc == stop; });
                    xtr_season_tune_opponents(b.memory, season, leg, round);
                    same(a, b, drivers, 8 * tuning);
                    ++count;
                }
    std::printf("%u Season opponent tuning cases matched\n", count);
}

void garage(Fixture& a, Fixture& b) {
    constexpr u32 entry[] = {0x8719c4, 0x871a02, 0x871a40, 0x871a7e, 0x871ac0};
    constexpr u16 price[] = {2300, 1200, 750, 1500, 750};
    unsigned buys = 0, exits = 0, polls = 0;
    for (unsigned upgrade = 0; upgrade < 5; ++upgrade)
        for (u32 wallet : {0u, u32(price[upgrade]) - 1u, u32(price[upgrade]), 9000u, 0xfffffffeu})
            for (u16 level : {0, 3, 4, 5})
                for (bool marked : {false, true})
                    for (u16 adjust : {0, 1}) {
                        for (auto* f : {&a, &b}) {
                            auto& m = f->ram;
                            m.write32(XTR_GARAGE_DRIVER, roster);
                            m.write16(adjustment, adjust);
                            m.write32(roster + money, wallet);
                            m.write16(roster + 6, 999);
                            m.write16(roster + 0xe + upgrade * 2u, level);
                            m.write8(roster + 0x18, marked ? 0xff : 0);
                        }
                        auto cpu = a.start(entry[upgrade]);
                        a.run(cpu, [](u32 pc) { return pc == stop; }, true);
                        const bool bought = xtr_buy_season_upgrade(b.memory, static_cast<XtrGarageUpgrade>(upgrade));
                        check(bought == (a.calls == std::vector<u32>{0x8716ca}), "Garage purchase redraw differs");
                        same(a, b, roster, stride);
                        ++buys;
                    }

    for (u16 players : {1, 2, 4})
        for (u16 seat = 0; seat < players; ++seat)
            for (u16 adjust : {0, 1}) {
                const u32 driver = roster + seat * stride;
                for (auto* f : {&a, &b}) {
                    auto& m = f->ram;
                    m.write16(adjustment, adjust);
                    m.write32(XTR_GARAGE_DRIVER, driver);
                    m.write16(XTR_GARAGE_COUNT, players);
                    m.write16(XTR_GARAGE_SEAT, seat);
                    m.write8(XTR_GARAGE_DONE, 0);
                    m.write16(driver + 2, seat);
                    m.write16(driver + 0xe, 4);
                    m.write16(driver + 0x10, 2);
                    m.write16(driver + 0x12, 3);
                }
                auto cpu = a.start(0x871b08);
                a.run(cpu, [](u32 pc) { return pc == stop; }, true);
                const bool next = xtr_next_garage_driver(b.memory);
                check(next == (a.calls == std::vector<u32>{0x86e486, 0x871844, 0x8716ca}), "Garage next driver differs");
                same(a, b, XTR_GARAGE_COUNT, 10);
                same(a, b, drivers, 8 * tuning);
                ++exits;
            }

    for (u16 seat : {0, 1, 2, 3, 4})
        for (u16 wait : {0, 1, 0xffff})
            for (u32 controls : {0u, 0x01010101u, 0x02020202u, 0x03030303u, 0x13131313u, 0x01020310u}) {
                for (auto* f : {&a, &b}) {
                    f->ram.write16(XTR_GARAGE_SEAT, seat);
                    f->ram.write8(XTR_GARAGE_DONE, 0);
                    f->ram.write32(0x878b36, controls);
                    f->ram.write16(0x878b30, wait);
                }
                auto cpu = a.start(0x87157e);
                a.run(cpu, [](u32 pc) { return pc == stop; });
                const auto action = xtr_poll_season_garage(b.memory);
                constexpr u32 targets[] = {0, 0x86e590, 0x86e4da, 0x86e52a};
                check(action != XTR_GARAGE_LEAVE, "Garage poll closed prematurely");
                check(targets[action] ? a.calls == std::vector<u32>{targets[action]} : a.calls.empty(),
                      "Garage input priority differs");
                if (targets[action]) xtr_menu_start_input_cooldown(b.memory);
                same(a, b, 0x878b30, 2);
                ++polls;
            }
    std::printf("%u garage purchase cases, %u exits and %u pad polls matched\n", buys, exits, polls);
}

void text(Fixture& a, Fixture& b) {
    unsigned count = 0;
    for (u16 mode : {1, 2})
        for (u16 entries : {1, 4, 8})
            for (bool final : {false, true}) {
                for (auto* f : {&a, &b}) {
                    auto& m = f->ram;
                    f->put_name(league, "CHALLENGE");
                    m.write16(XTR_SEASON_SETTINGS + 0x62, 0);
                    m.write16(XTR_SEASON_SETTINGS, mode);
                    m.write8(XTR_SEASON_FINAL_STANDINGS, final);
                    m.write16(XTR_SEASON_SETTINGS + 0xa, 1);
                    m.write16(XTR_SEASON_SETTINGS + 0xc, 0);
                    m.write16(XTR_SEASON_SETTINGS + 0xe, static_cast<u16>(entries - 1));
                    for (unsigned i = 0; i < 8; ++i) {
                        f->put_name(0x878388u + i * 8u, "CAR" + std::to_string(i));
                        m.write32(grid + 4u * i, roster + i * stride);
                        m.write16(roster + i * stride, (i & 1u) == 0);
                        m.write16(roster + i * stride + 2, static_cast<u16>(7 - i));
                        m.write16(roster + i * stride + 6, static_cast<u16>(i ? (i + final) * i : 0));
                    }
                }
                auto cpu = a.start(0x872f08);
                a.run(cpu, [](u32 pc) { return pc == 0x8730de; });
                b.lines.clear();
                check(xtr_draw_season_standings(b.memory, Fixture::draw, &b), "C standings rejected the fixture");
                check(a.lines == b.lines, "Season standings text differs");
                same(a, b, 0x878312, 2);
                same(a, b, 0x877db7, 5);
                ++count;
            }
    for (u32 cash : {0u, 1u, 8759u, 121212u, 0xffffffffu}) {
        for (auto* f : {&a, &b}) {
            auto& m = f->ram;
            m.write32(XTR_GARAGE_DRIVER, roster);
            m.write16(XTR_GARAGE_SEAT, 2);
            m.write32(roster + money, cash);
            m.write16(roster + 6, static_cast<u16>(cash % 109u));
            for (unsigned i = 0; i < 5; ++i)
                m.write16(roster + 0xe + 2u * i, static_cast<u16>((i + cash % 3u) % 5u));
        }
        auto cpu = a.start(0x8716ca);
        a.run(cpu, [](u32 pc) { return pc == stop; });
        b.lines.clear();
        xtr_draw_garage_details(b.memory, Fixture::draw, &b);
        check(a.lines == b.lines, "Season garage text differs");
        same(a, b, 0x877db7, 5);
        same(a, b, 0x877dc4, 1);
    }
    std::printf("%u standings and five garage readouts matched\n", count);
}

void post_race(Fixture& a, Fixture& b) {
    constexpr u32 settings = XTR_SEASON_SETTINGS, course = 0x17200, record = 0x17300;
    unsigned screens = 0;
    for (u16 mode : {1, 2, 3, 4})
        for (u16 count : {1, 4, 8})
            for (bool dnf : {false, true}) {
                for (auto* f : {&a, &b}) {
                    auto& m = f->ram;
                    const bool arena = mode == 4;
                    f->put_name(course, arena ? "CITY ARENA D" : "CITY CIRCUIT");
                    m.write32(0x878556, course);
                    m.write16(settings, mode);
                    m.write16(settings + 0xa, 1);
                    m.write16(settings + 0xc, arena ? count - 1 : 0);
                    m.write16(settings + 0xe, arena ? 0 : count - 1);
                    m.write8(XTR_SEASON_FINAL_STANDINGS, 0);
                    constexpr u16 laps[] = {0, 0xfff6, 5999, 6000, 6001, 18492, 32766, 0xffff};
                    for (unsigned i = 0; i < 8; ++i) {
                        const auto driver = roster + stride * i;
                        f->put_name(0x878388u + i * 8u, "CAR" + std::to_string(i));
                        m.write16(0x883d9cu + 2u * i, static_cast<u16>(7 - i));
                        m.write16(driver, i % 2);
                        m.write16(driver + 2, static_cast<u16>(i));
                        m.write16(driver + 4, dnf ? 0xffff : 0);
                        m.write16(driver + 0xc, laps[i]);
                        m.write16(0x878334u + 2u * i, static_cast<u16>(i * 101));
                        m.write32(0x878344u + 4u * i, 0x10000u + i * 239u);
                        for (unsigned opponent = 0; opponent < 8; ++opponent)
                            m.write8(driver + 0x1a + opponent, static_cast<u8>(0x78 + 3 * i - 5 * opponent));
                    }
                }
                auto cpu = a.start(mode == 4 ? 0x872b2e : 0x872c7a);
                a.run(cpu, [](u32 pc) { return pc == 0x8730de; });
                const auto page = xtr_post_race_page(b.memory);
                check(page == (mode == 4 ? XTR_POST_ARENA : mode == 2 ? XTR_POST_SEASON_RANKS : XTR_POST_RANKS),
                      "Post-race page selection differs");
                b.lines.clear();
                check(xtr_draw_post_race(b.memory, page, Fixture::draw, &b), "C rejected the results fixture");
                check(a.lines == b.lines, "Post-race text differs");
                same(a, b, 0x878312, 2);
                ++screens;
            }

    unsigned records = 0;
    for (u16 old_time : {0, 1234, 4567, 0xffff})
        for (u16 gate : {0, 1, 2, 3, 4, 5}) {
            for (auto* f : {&a, &b}) {
                auto& m = f->ram;
                m.write16(settings + 0x60, gate == 1);
                m.write8(settings + 0x67, gate == 2);
                m.write8(settings + 0x69, gate == 3);
                m.write8(settings + 0x4a, gate == 4);
                m.write32(0x878560, record);
                m.write32(record + 0x20, 0x58595a00);
                m.write16(record + 0x24, old_time);
                m.write8(0x877eea + 14 + 3, gate == 5);
                for (unsigned i = 0; i < 8; ++i) {
                    const auto driver = roster + stride * i;
                    m.write16(driver, i == 1 || i == 4 || i == 6);
                    m.write16(driver + 0xc, i == 1 ? 2000 : i == 4 ? 1234 : 0xfff6);
                }
            }
            auto cpu = a.start(0x8730f8);
            a.run(cpu, [](u32 pc) { return pc == stop || pc == 0x87318a; });
            XtrInitials entry{};
            const bool promoted = xtr_begin_initials(b.memory, &entry);
            check(promoted == (cpu.pc == 0x87318a), "Lap record gate differs");
            same(a, b, record + 0x24, 2);
            if (promoted)
                check(entry.player == (cpu.d[0] & 0xffffu) && entry.player == 1 &&
                      entry.letter == 'A' && b.ram.peek32(record + 0x20) == 0, "Wrong record claimant");
            ++records;
        }

    unsigned initials = 0;
    for (unsigned player : {0u, 3u})
        for (unsigned entered : {0u, 1u, 2u})
            for (u8 letter : {'A', 'Z', '['})
                for (u8 key : {0, 1, 2, 3, 16, 17})
                    for (u16 state : {0, 1, 2}) {
                        for (auto* f : {&a, &b}) {
                            auto& m = f->ram;
                            m.write32(record + 0x20, entered == 2 ? 0x41420000 : entered == 1 ? 0x41000000 : 0);
                            m.write16(0x878b30, state == 1 ? 1 : 0);
                            m.write8(0x876a7b, state == 2 ? 0xff : 0);
                            m.write32(0x878b36, static_cast<u32>(key) << (8 * player));
                        }
                        auto cpu = a.start(0x873284);
                        cpu.d[4] = 8 * player;
                        cpu.d[5] = letter;
                        cpu.d[6] = 14 + entered;
                        cpu.d[7] = entered;
                        cpu.a[1] = record + 0x20 + entered;
                        a.runtime.step_block(cpu);
                        a.run(cpu, [](u32 pc) { return pc == 0x873284 || pc == 0x87335a; });
                        XtrInitials entry{record, player, entered, letter};
                        const auto action = xtr_initials_tick(b.memory, &entry);
                        same(a, b, record + 0x20, 4);
                        same(a, b, 0x878b30, 2);
                        same(a, b, 0x876a7b, 1);
                        check(entry.entered == static_cast<u16>(cpu.d[7]) &&
                              entry.letter == static_cast<u8>(cpu.d[5]) &&
                              (action == XTR_INITIALS_DONE) == (cpu.pc == 0x87335a), "Initials state differs");
                        b.lines.clear();
                        if (action == XTR_INITIALS_ERASED)
                            b.lines.emplace_back(" ", 15 + entry.entered, 16, 4);
                        if (action != XTR_INITIALS_WAITING && action != XTR_INITIALS_DONE)
                            b.lines.emplace_back(std::string(1, entry.letter == '[' ? '<' : entry.letter),
                                                 14 + entry.entered, 16, 4);
                        check(a.lines == b.lines, "Initials glyph update differs");
                        ++initials;
                    }
    std::printf("%u result layouts, %u record gates and %u initials fields matched\n",
                screens, records, initials);
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply the authored FrontEnd.xtrp");
        std::ifstream source(argv[1], std::ios::binary);
        const std::vector<u8> bytes{std::istreambuf_iterator<char>{source}, {}};
        const xtr::ProgramImage image(bytes);
        Fixture original(image, true), native(image, false);
        schedule(original, native);
        tune(original, native);
        garage(original, native);
        text(original, native);
        post_race(original, native);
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
