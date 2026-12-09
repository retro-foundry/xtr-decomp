#include "native_callback.hpp"
#include "frontend_services.h"
#include "amiga_recomp/fragment_68020.hpp"

#include <array>
#include <cstdio>
#include <random>
#include <stdexcept>

namespace {
namespace native = xtr::abi;
namespace reference = arecomp;
using std::uint32_t;

void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

template <unsigned Bits>
void compare(uint32_t left, uint32_t right, unsigned shift, unsigned flags) {
    native::CallbackFrame a{};
    reference::M68kState b{};
    auto reset = [&] {
        a.set_ccr(flags);
        b.set_ccr(flags);
    };
    reset();
    check(native::sem::add<Bits>(a, left, right) == reference::sem::add<Bits>(b, left, right) &&
          a.ccr() == b.ccr(), "Callback sum or status differs");
    reset();
    check(native::sem::sub<Bits>(a, left, right) == reference::sem::sub<Bits>(b, left, right) &&
          a.ccr() == b.ccr(), "Callback difference or status differs");
    reset();
    native::sem::cmp<Bits>(a, left, right);
    reference::sem::cmp<Bits>(b, left, right);
    check(a.ccr() == b.ccr(), "Comparison status differs");
    reset();
    native::sem::logic_flags<Bits>(a, left);
    reference::sem::logic_flags<Bits>(b, left);
    check(a.ccr() == b.ccr(), "Logical status differs");
    reset();
    check(native::sem::lsr<Bits>(a, left, shift) == reference::sem::lsr<Bits>(b, left, shift) &&
          a.ccr() == b.ccr(), "Callback shift or status differs");
}

template <unsigned Bits>
void compare_wide() {
    const auto mask = xtr_word_mask(Bits);
    const auto sign = 1u << (Bits - 1);
    const std::array edges{0u, 1u, sign - 1, sign, sign + 1, mask - 1, mask, 0xffffffffu};
    for (auto left : edges)
        for (auto right : edges)
            for (unsigned shift = 0; shift <= Bits + 1; ++shift)
                for (unsigned flags : {0u, 31u}) compare<Bits>(left, right, shift, flags);
    uint32_t cursor = 0x585452;
    for (unsigned i = 0; i < 20000; ++i) {
        const auto left = cursor = cursor * 1664525u + 1013904223u;
        const auto right = cursor = cursor * 1664525u + 1013904223u;
        compare<Bits>(left, right, i % (Bits + 2), i & 31u);
    }
}

void check_storage() {
    native::HostStorage game;
    native::CallbackIO io(game);
    reference::GuestMemory original(0xffffffffu);
    original.set_strict_unmapped(true);
    original.add_ram(0, XTR_LOW_END, reference::RegionKind::Fast);
    original.add_ram(XTR_LOW_END, XTR_RACE_END - XTR_LOW_END, reference::RegionKind::Fast);
    original.add_ram(XTR_SOUND_MAILBOX, XTR_DATA_PAGE, reference::RegionKind::Fast);
    reference::Runtime rt(original);

    for (uint32_t seam : {uint32_t(XTR_DATA_PAGE), uint32_t(XTR_LOW_END), uint32_t(XTR_RACE_END)}) {
        const uint32_t at = seam - 2;
        io.write32(at, 0x12345678);
        rt.write32(at, 0x12345678);
        native::write_data32(io, at - 1, 0x89abcdef);
        reference::write_ram32_68020(rt, at - 1, 0x89abcdef);
        const std::array<std::uint8_t, 4> source{0x22, 0x44, 0xa1, 0xf2};
        check(game.load(seam - 1, source.data(), source.size()) &&
              original.load(seam - 1, source.data(), source.size()), "Data burst should cross adjacent banks");
        for (uint32_t offset = seam - 6; offset < seam + 6; ++offset) {
            check(game.peek8(offset) == original.peek8(offset) &&
                  game.peek16(offset) == original.peek16(offset) &&
                  game.peek32(offset) == original.peek32(offset), "Data layout differs at a bank seam");
            check(native::read_data16(io, offset) == reference::read_ram16_68020(rt, offset) &&
                  native::read_data32(io, offset) == reference::read_ram32_68020(rt, offset),
                  "Packed callback read differs");
        }
        if (seam != XTR_DATA_PAGE) check(!game.span(at, 4), "Direct span must remain within its bank");
    }

    native::CallbackFrame frame{};
    frame.a[7] = 0x1021;
    native::push_data32(io, frame, 0x86c674);
    check(frame.a[7] == 0x101d && native::pop_data32(io, frame) == 0x86c674 &&
          frame.a[7] == 0x1021, "Packed callback return stack differs");
    check(!game.span(XTR_STORAGE_END, 1) && !game.span(1, UINT64_MAX) &&
          game.peek32(0xfffffffc) == 0xffffffffu, "Read outside the XTR banks");
    const std::uint8_t untouched = game.peek8(XTR_STORAGE_END - 1);
    check(!game.load(XTR_STORAGE_END - 1, &untouched, 2) &&
          game.peek8(XTR_STORAGE_END - 1) == untouched, "Out-of-range load must not write");
    try {
        io.write8(XTR_STORAGE_END, 0);
        check(false, "Unmapped write must fail");
    } catch (const native::MemoryFault& fault) {
        check(!fault.read && fault.address == XTR_STORAGE_END, "Wrong unmapped write context");
    }
    try {
        (void)io.read16(1);
        check(false, "Aligned word accessor must reject an odd offset");
    } catch (const native::MemoryFault& fault) {
        check(fault.read && fault.address == 1, "Wrong read alignment context");
    }
}

void check_service_entropy() {
    native::HostStorage game;
    const XtrFrontServiceMemory binding{
        {&game, [](void* ctx, uint32_t address, uint32_t size) {
             return static_cast<native::HostStorage*>(ctx)->span(address, size);
         }},
        nullptr, nullptr,
    };
    for (uint32_t seed : {0u, 5489u, 0x585452u, 0xffffffffu}) {
        XtrFrontServices services{};
        check(xtr_front_services_open(&services, binding, {}, nullptr, 0, seed), "Could not open native services");
        std::mt19937 baseline(seed);
        bool identical = true;
        for (unsigned i = 0; i < 4096; ++i) {
            std::uint16_t word;
            const auto fault = xtr_front_service_entropy(&services, &word);
            identical = identical && !fault.reason && word == static_cast<std::uint16_t>(baseline());
        }
        xtr_front_services_close(&services);
        check(identical, "Native service entropy differs from the previous host sequence");
    }
}
}

int main() {
    try {
        for (unsigned left = 0; left < 256; ++left)
            for (unsigned right = 0; right < 256; ++right)
                compare<8>(left, right, (left + right) % 10, (left ^ right) & 31u);
        compare_wide<16>();
        compare_wide<32>();
        check_storage();
        check_service_entropy();
        std::puts("Native callback arithmetic, packed access and storage boundaries match the reference.");
        std::puts("16,384 host entropy words match the previous MT19937 sequence.");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
