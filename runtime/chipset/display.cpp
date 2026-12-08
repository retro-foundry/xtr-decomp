// Bitplanes, palette, sprites and the display window (AMIGA_RECOMP.md 20, 21).
//
// The beam walks the line one colour clock at a time and pixels are produced
// as it goes, so a Copper write that lands mid-line changes the colour of the
// pixels after it and not the ones before. That is what raster bars, split
// palettes and mid-screen mode changes depend on.
//
// Bitplane DMA runs in groups. Indexed scanout can convert each group
// to chunky pixels, then apply the active palette when it draws those pixels.

#include <algorithm>
#include <bit>
#include <cstring>

#include "amiga_recomp/chipset.hpp"

namespace arecomp {

namespace {
template <u32 Rows, u32 Shift, u64 Mask>
void transpose_step(std::array<u64, 8>& lanes) {
    for (u32 group = 0; group < lanes.size(); group += 2 * Rows) {
        for (u32 i = group; i < group + Rows; ++i) {
            auto& a = lanes[i];
            auto& b = lanes[i + Rows];
            const u64 exchange = (a ^ (b << Shift)) & Mask;
            a ^= exchange;
            b ^= exchange >> Shift;
        }
    }
}

void unpack_indexed_group(const std::array<u64, 8>& planes, u8* indices, u32 pixels) {
    if constexpr (std::endian::native == std::endian::little) {
        if (pixels == 64) {
            auto lanes = planes;
            // Transpose the bits in all eight byte lanes at once, then
            // transpose the bytes to put the pixel indices in scanout order.
            transpose_step<1, 1, 0xaaaaaaaaaaaaaaaaull>(lanes);
            transpose_step<2, 2, 0xccccccccccccccccull>(lanes);
            transpose_step<4, 4, 0xf0f0f0f0f0f0f0f0ull>(lanes);
            transpose_step<1, 8, 0xff00ff00ff00ff00ull>(lanes);
            transpose_step<2, 16, 0xffff0000ffff0000ull>(lanes);
            transpose_step<4, 32, 0xffffffff00000000ull>(lanes);
            std::memcpy(indices, lanes.data(), lanes.size() * sizeof(u64));
            return;
        }
    }
    for (u32 bit = 0; bit < pixels; bit += 8) {
        u64 block = 0;
        for (u32 plane = 0; plane < planes.size(); ++plane)
            block |= ((planes[plane] >> bit) & 0xff) << (plane * 8);

        // Transpose an 8 by 8 bit matrix. Each output byte is one pixel.
        u64 swap = (block ^ (block >> 7)) & 0x00aa00aa00aa00aaull;
        block ^= swap ^ (swap << 7);
        swap = (block ^ (block >> 14)) & 0x0000cccc0000ccccull;
        block ^= swap ^ (swap << 14);
        swap = (block ^ (block >> 28)) & 0x00000000f0f0f0f0ull;
        block ^= swap ^ (swap << 28);
        for (u32 pixel = 0; pixel < 8; ++pixel)
            indices[bit + pixel] = static_cast<u8>(block >> (pixel * 8));
    }
}

u32 word_shifter_origin(u32 ddf_start) {
    return 2 * ((ddf_start + 8 + 7) / 8) * 8 + 1;
}
} // namespace

bool Chipset::import_original_ocs_blank_display(const std::vector<u8>& raw, u32 vp, u32 hp) {
    if (now_ || frames_ || config_.widescreen.enabled || config_.aga_palette ||
        config_.aga_bitplane_fetch || raw.size() != 360 ||
        raw[0] || raw[1] || raw[2] || raw[3]) return false;
    auto imported = regs_;
    unsigned at = 4;
    for (unsigned offset = 0; offset < 0x200; offset += 2) {
        if ((offset >= 0xa0 && offset < 0xe0) || (offset >= 0x120 && offset < 0x180)) continue;
        if ((offset >= 0x08e && offset <= 0x094) || (offset >= 0x0e0 && offset < 0x120) ||
            (offset >= 0x180 && offset < 0x1c0))
            imported[offset >> 1] = static_cast<u16>(raw[at] << 8 | raw[at+1]);
        at += 2;
    }
    const auto word = [&](unsigned offset) { return imported[offset >> 1]; };
    const u16 con0 = word(reg::BPLCON0);
    const unsigned planes = (con0 >> 12) & 7;
    const unsigned blank_end = config_.standard == VideoStandard::Pal ? 26 : 21;
    if (vp > blank_end || vp >= (word(reg::DIWSTRT) >> 8) ||
        hp >= (word(reg::DDFSTRT) & 0xfc) || (con0 & ~0xf200u) ||
        planes > ((con0 & BPLCON0_HIRES) ? 4u : 6u) ||
        word(reg::DDFSTRT) > word(reg::DDFSTOP) || word(reg::DDFSTOP) >= colour_clocks_per_line_)
        return false;
    std::array<u32, 8> pointers;
    for (unsigned i = 0; i < 8; ++i) {
        pointers[i] = static_cast<u32>(word(reg::BPL1PTH + i*4)) << 16 | word(reg::BPL1PTL + i*4);
        if (pointers[i] & ~0x1ffffeu) return false;
    }
    for (unsigned offset = 0x180; offset < 0x1c0; offset += 2)
        if (word(offset) & 0xf000) return false;
    regs_ = imported;
    bpl_pointer_ = pointers;
    configure_frame_view();
    // Early blank has no visible rows or source fetch to resume. Clear only
    // the native display line state; begin_line would also perform sprite DMA.
    display_.fetching = false; display_.fetched_words = 0; display_.out_x = 0;
    schedule_bitplane_fetch(hpos_);
    shift_.fill(0); shift_count_.fill(0); last_index_ = 0; last_index_valid_ = false;
    return true;
}

bool Chipset::import_restored_original_ocs_sprites(
    const std::array<std::vector<u8>, 8>& channels, u32 original_vpos) {
    if (now_ != 0 || frames_ != 0 || original_vpos >= lines_per_frame_) return false;
    std::array<Sprite, 8> imported{};
    for (unsigned i = 0; i < 8; ++i) {
        const auto& raw = channels[i];
        if (raw.size() != 25 || raw[24] > 1) return false;
        // Native OCS supports one fetched pair, not AGA expanded data banks.
        for (unsigned j = 12; j < 24; ++j) if (raw[j]) return false;
        auto word = [&](unsigned at) { return static_cast<u16>(raw[at] << 8 | raw[at+1]); };
        auto& s = imported[i];
        s.pointer = static_cast<u32>(word(0)) << 16 | word(2);
        if (s.pointer & ~0x1ffffeu) return false;
        s.pos = word(4); s.ctl = word(6);
        if (s.ctl & 0x80) return false; // attached-pair rendering is not qualified
        s.data_a = word(8); s.data_b = word(10); s.armed = raw[24] != 0;
        s.start_line = (s.pos >> 8) | ((s.ctl & 4) << 6);
        s.stop_line = (s.ctl >> 8) | ((s.ctl & 2) << 7);
        s.x = ((s.pos & 255) << 1) | (s.ctl & 1);
        // Original memset + SPRxCTLPOS: a start can enable DMA, while a
        // coincident stop wins. Refuse a possible active transfer rather than
        // inventing its missing dmacycle/fetch phase. Blank-line starts are
        // conservatively refused too; original blanking ownership is separate.
        if (original_vpos == s.start_line && original_vpos != s.stop_line) return false;
    }
    sprites_ = imported;
    sprite_row_dirty_ = true;
    for (unsigned i = 0; i < 8; ++i) {
        const auto& s = sprites_[i];
        regs_[(reg::SPR0PTH + i * 4) >> 1] = static_cast<u16>(s.pointer >> 16);
        regs_[(reg::SPR0PTL + i * 4) >> 1] = static_cast<u16>(s.pointer);
        const unsigned base = (reg::SPR0POS + i * 8) >> 1;
        regs_[base] = s.pos; regs_[base+1] = s.ctl;
        regs_[base+2] = s.data_a; regs_[base+3] = s.data_b;
    }
    return true;
}

namespace {

constexpr u32 kDmaAddressMask = 0x001ffffe;
constexpr u16 kPaletteRead = 0x0100; // BPLCON2 RDRAM
constexpr u16 kPaletteLow = 0x0200;  // BPLCON3 LOCT

constexpr u32 palette_slot(u16 bplcon3, u32 slot) noexcept {
    return (bplcon3 >> 13) * 32 + slot;
}

// Amiga colour registers are 12-bit: 0x0RGB. Scaling each nibble by 17 maps
// 0..15 onto 0..255 without drifting away from white.
u32 expand_colour(u16 value) {
    const u32 r = (value >> 8) & 0x0f;
    const u32 g = (value >> 4) & 0x0f;
    const u32 b = value & 0x0f;
    return 0xff000000u | (r * 17u << 16) | (g * 17u << 8) | (b * 17u);
}

} // namespace

bool Chipset::import_original_aga_palette(std::span<const u8> agac, u16 bplcon2, u16 bplcon3) {
    if (!config_.aga_palette || now_ || frames_ || agac.size() != aga_colours_.size() * 4)
        return false;
    std::array<u32, 256> imported;
    for (std::size_t index = 0; index < imported.size(); ++index) {
        const u32 value = be32(agac.data() + 4 * index);
        if (value & ~(kAgaGenlock | kAgaRgb)) return false;
        imported[index] = value;
    }
    aga_colours_ = imported;
    regs_[reg::BPLCON2 >> 1] = bplcon2 & 0x7fff;
    regs_[reg::BPLCON3 >> 1] = bplcon3;
    return true;
}

u16 Chipset::read_aga_colour(u32 slot) const {
    if (!(regs_[reg::BPLCON2 >> 1] & kPaletteRead)) return 0xffff;
    const u16 bplcon3 = regs_[reg::BPLCON3 >> 1];
    const u32 colour = aga_colours_[palette_slot(bplcon3, slot)];
    const bool low = (bplcon3 & kPaletteLow) != 0;
    const u32 nibbles = low ? colour : colour >> 4;
    u16 result = static_cast<u16>(((nibbles >> 8) & 0xf00) |
                                  ((nibbles >> 4) & 0x0f0) | (nibbles & 0x00f));
    // The reference reads the genlock flag for the unbanked register number.
    if (!low && (aga_colours_[slot] & kAgaGenlock)) result |= 0x8000;
    return result;
}

void Chipset::write_aga_colour(u32 slot, u16 value) {
    if (regs_[reg::BPLCON2 >> 1] & kPaletteRead) return;
    const u16 bplcon3 = regs_[reg::BPLCON3 >> 1];
    u32& colour = aga_colours_[palette_slot(bplcon3, slot)];
    const u32 previous = colour;
    const u32 nibbles = ((value & 0xf00u) << 8) | ((value & 0xf0u) << 4) | (value & 0x0fu);
    if (bplcon3 & kPaletteLow)
        colour = (colour & (kAgaGenlock | 0x00f0f0f0u)) | nibbles;
    else
        colour = nibbles * 17u | (static_cast<u32>(value & 0x8000u) << 16);
    if ((previous ^ colour) & kAgaRgb) sprite_palette_dirty_ = true;
    regs_[(reg::COLOR00 >> 1) + slot] = value & 0x8fff;
}

u32 Chipset::palette_colour(u32 index) const {
    if (config_.aga_palette) return 0xff000000u | (aga_colours_[index & 255] & kAgaRgb);
    return expand_colour(regs_[(reg::COLOR00 >> 1) + (index & 31)]);
}

u32 Chipset::bitplane_fetch_words() const {
    if (!config_.aga_bitplane_fetch) return 1;
    constexpr u32 words_by_mode[] = {1, 2, 2, 4};
    return words_by_mode[regs_[reg::FMODE >> 1] & 3];
}

u32 Chipset::bitplane_dma_planes() const {
    if (config_.aga_bitplane_fetch && display_.hires && bitplane_fetch_words() == 1 &&
        display_.planes > 4) return 0;
    return display_.planes;
}

void Chipset::recompute_display_window() {
    invalidate_chunky_playfield();
    const u16 bplcon0 = regs_[reg::BPLCON0 >> 1];
    const u16 bplcon1 = regs_[reg::BPLCON1 >> 1];
    const u16 diwstrt = regs_[reg::DIWSTRT >> 1];
    const u16 diwstop = regs_[reg::DIWSTOP >> 1];
    const u16 ddfstrt = regs_[reg::DDFSTRT >> 1];
    const u16 ddfstop = regs_[reg::DDFSTOP >> 1];

    display_.hires = (bplcon0 & BPLCON0_HIRES) != 0;
    display_.planes = (bplcon0 & BPLCON0_BPU_MASK) >> BPLCON0_BPU_SHIFT;
    if ((config_.aga_palette || config_.aga_bitplane_fetch) && (bplcon0 & BPLCON0_BPU3))
        display_.planes = display_.planes == 0 ? 8 : 0;
    display_.ham = (bplcon0 & BPLCON0_HAM) != 0;
    display_.dual_playfield = (bplcon0 & BPLCON0_DBLPF) != 0;
    display_.scroll_pf1 = bplcon1 & 0x0f;
    display_.scroll_pf2 = (bplcon1 >> 4) & 0x0f;
    if (config_.aga_bitplane_fetch && display_.hires) {
        // AGA extends each playfield's delay with two high bits and a
        // subpixel pair. Hires consumes two pixels per lores delay unit
        // and wraps within the current fetch width.
        const u32 delay_mask = 8 * bitplane_fetch_words() - 1;
        display_.scroll_pf1 = 2 * ((display_.scroll_pf1 | ((bplcon1 >> 6) & 0x30)) & delay_mask)
                            + ((bplcon1 >> 9) & 1);
        display_.scroll_pf2 = 2 * ((display_.scroll_pf2 | ((bplcon1 >> 10) & 0x30)) & delay_mask)
                            + ((bplcon1 >> 13) & 1);
    }

    // Display window. Horizontal values are lores pixels; DIWSTOP's high bit
    // is implied, and its vertical stop rolls over past 255.
    display_.diw_start_x = diwstrt & 0xff;
    display_.diw_stop_x = (diwstop & 0xff) | 0x100;
    display_.diw_start_y = (diwstrt >> 8) & 0xff;
    const u32 vstop = (diwstop >> 8) & 0xff;
    display_.diw_stop_y = vstop >= 0x80 ? vstop : vstop + 0x100;

    // Fetch window, in colour clocks.
    const u32 ddf_mask = config_.aga_bitplane_fetch ? 0xfe : 0xfc;
    u32 ddf_start = ddfstrt & ddf_mask;
    u32 ddf_stop = ddfstop & ddf_mask;

    // Widescreen extension: pull the fetch window outwards by whole fetch
    // blocks, so the hardware reads the columns the game already renders
    // outside its display window (docs/widescreen.md).
    const u32 group_words = bitplane_fetch_words();
    const u32 block = (display_.hires ? 4u : 8u) * group_words;
    const u32 block_lores_px = 2 * block;
    u32 extra_blocks = 0;
    display_.extra_left_px = 0;
    display_.extra_right_px = 0;
    display_.extra_left_words = 0;
    if (config_.widescreen.enabled) {
        u32 left_blocks = config_.widescreen.extra_left / block_lores_px;
        const u32 right_blocks = config_.widescreen.extra_right / block_lores_px;

        // Never fetch before the start of the line.
        left_blocks = std::min(left_blocks, ddf_start / block);
        ddf_start -= left_blocks * block;
        ddf_stop = std::min(ddf_stop + right_blocks * block,
                            colour_clocks_per_line_ - block);

        extra_blocks = left_blocks + right_blocks;
        // The view must be extended by exactly what the fetch window gained,
        // or the picture slides sideways relative to the extra columns.
        display_.extra_left_px = left_blocks * block_lores_px;
        display_.extra_right_px = right_blocks * block_lores_px;
        display_.extra_left_words = left_blocks * group_words;
    }

    display_.ddf_start = ddf_start;
    display_.ddf_stop = ddf_stop;

    if (ddf_stop < ddf_start) {
        display_.fetch_words = 0;
    } else if (config_.aga_bitplane_fetch) {
        // Stop after the first eight clocks of the fetch unit at or after
        // DDFSTOP. In 16-bit hires, two groups can fit in the last unit.
        const u32 fetch_unit = std::max(block, 8u);
        const u32 final_start = (ddf_stop - ddf_start + fetch_unit - 1) / fetch_unit * fetch_unit;
        display_.fetch_words = ((final_start + 8 + block - 1) / block) * group_words;
    } else {
        display_.fetch_words = display_.hires ? ((ddf_stop - ddf_start) / 4) + 2
                                              : ((ddf_stop - ddf_start) / 8) + 1;
    }
    display_.extra_words = extra_blocks * group_words;
    update_shifter_bounds();
    schedule_bitplane_fetch(hpos_);
}

void Chipset::update_shifter_bounds() {
    display_.word_shifter_origin = word_shifter_origin(display_.ddf_start);
    display_.index_mask = (1u << display_.planes) - 1;
    display_.lores_word_shifter = config_.aga_bitplane_fetch && !display_.hires && bitplane_fetch_words() == 1;
    display_.lores_body = {};
    if (display_.hires || display_.scroll_pf1 != display_.scroll_pf2) return;

    const u32 view_end = display_.view_x0 + display_.view_w;
    const u32 origin = display_.lores_word_shifter ? display_.word_shifter_origin : 0;
    const u32 view_start = std::max(display_.view_x0, origin);
    const auto complete_clocks = [](u32 start, u32 end) {
        constexpr u32 pixels = kLoresPixelsPerColourClock;
        const u32 first = start / pixels + (start % pixels != 0);
        const u32 stop = end / pixels;
        return Display::ClockSpan{first, stop > first ? stop - first : 0};
    };
    display_.lores_body[0] = complete_clocks(std::max(view_start, display_.diw_start_x),
                                            std::min(view_end, display_.diw_stop_x));
    display_.lores_body[1] = complete_clocks(view_start, view_end);
}

void Chipset::schedule_bitplane_fetch(u32 first_clock) {
    bitplane_fetch_hpos_ = colour_clocks_per_line_;
    if (!bitplane_dma_planes() || display_.fetched_words >= display_.fetch_words) return;
    if (vpos_ < display_.diw_start_y || vpos_ >= display_.diw_stop_y) return;
    const u32 start = display_.ddf_start;
    const u32 first = std::max(first_clock, start);
    if (first >= colour_clocks_per_line_) return;
    // FMODE selects 1, 2 or 4 words. Align to the group's phase at DDFSTRT.
    const u32 mask = (display_.hires ? 4u : 8u) * bitplane_fetch_words() - 1;
    const u32 clock = first + ((start - first) & mask);
    if (clock < colour_clocks_per_line_ && (config_.aga_bitplane_fetch || clock <= display_.ddf_stop))
        bitplane_fetch_hpos_ = clock;
}

bool Chipset::bitplane_reads_disjoint(u32 stop, GuestAddr address, u32 size) const {
    constexpr u32 chip_bytes = kDmaAddressMask + 2;
    if (!size || address >= chip_bytes || size > chip_bytes - address ||
        (memory_.address_mask() & (chip_bytes - 1)) != chip_bytes - 1)
        return false;
    constexpr u16 enabled = DMAF_MASTER | DMAF_RASTER;
    if (bitplane_fetch_hpos_ >= stop || (regs_[reg::DMACON >> 1] & enabled) != enabled)
        return true;

    const u32 words = bitplane_fetch_words();
    const u32 group_clocks = (display_.hires ? 4u : 8u) * words;
    const u32 groups = (stop - 1 - bitplane_fetch_hpos_) / group_clocks + 1;
    const u32 group_bytes = 2 * words;
    const u32 span = groups * group_bytes;
    for (u32 plane = 0; plane < display_.planes; ++plane) {
        const u32 pointer = bpl_pointer_[plane];
        if (pointer & ~kDmaAddressMask) return false;
        // Bound both lanes of a widened fetch, even when one is repeated.
        const u32 first = pointer & ~(group_bytes - 1);
        if (span > chip_bytes - first ||
            (address < first + span && first < address + size))
            return false;
    }
    return true;
}

void Chipset::step_bitplane_fetch(bool dma_enabled) {
    const u32 words = bitplane_fetch_words();
    if (dma_enabled) {
        display_.fetched_words += words;
        display_.fetching = true;
        if (discard_cropped_bitplane_data_ && !draws_scanline()) {
            for (u32 plane = 0; plane < display_.planes; ++plane)
                bpl_pointer_[plane] = (bpl_pointer_[plane] + 2 * words) & kDmaAddressMask;
        } else {
            fetch_bitplane_words(words);
        }
    }
    // The current slot already has the display window and fetch phase.
    // Register writes rebuild the schedule before the next slot is serviced.
    const u32 next = hpos_ + (display_.hires ? 4u : 8u) * words;
    const bool remaining = display_.fetched_words < display_.fetch_words &&
                           next < colour_clocks_per_line_ &&
                           (config_.aga_bitplane_fetch || next <= display_.ddf_stop);
    bitplane_fetch_hpos_ = remaining ? next : colour_clocks_per_line_;
}

void Chipset::fetch_bitplane_words(u32 words) {
    const u32 mode = words > 1 ? regs_[reg::FMODE >> 1] & 3 : 0;
    const u32 bits = 16 * words;
    const bool shared_position = chunky_indices_valid_;
    const u32 indexed_count = shift_count_[0];
    for (u32 plane = 0; plane < display_.planes; ++plane) {
        const u32 pointer = bpl_pointer_[plane];
        u64 group;
        if (words == 1) {
            group = memory_.peek16(pointer);
        } else {
            const bool repeat_word = (pointer & 2) || mode == 2;
            const auto read_lane = [&](u32 address) -> u32 {
                if (!repeat_word) return memory_.peek32(address);
                const u32 word = memory_.peek16(address + (pointer & 2));
                return (word << 16) | word;
            };
            // A quadword starting at its second longword uses that lane twice.
            const u32 first = pointer & ~3u;
            const u32 low = read_lane(words == 4 ? first | 4u : first);
            group = low;
            if (words == 4) {
                const u32 high = (first & 4) ? low : read_lane(first);
                group |= static_cast<u64>(high) << 32;
            }
        }
        bpl_pointer_[plane] = (pointer + 2 * words) & kDmaAddressMask;
        regs_[(reg::BPL1DAT + plane * 2) >> 1] = static_cast<u16>(group);
        if (config_.aga_bitplane_fetch) {
            aga_shift_older_[plane] = bits == 64 ? aga_shift_high_[plane]
                : (aga_shift_older_[plane] << bits) | (aga_shift_high_[plane] >> (64 - bits));
            aga_shift_high_[plane] = bits == 64 ? shift_[plane]
                : (aga_shift_high_[plane] << bits) | (shift_[plane] >> (64 - bits));
        }
        shift_[plane] = bits == 64 ? group : (shift_[plane] << bits) | group;
        shift_count_[plane] = (shared_position ? indexed_count : shift_count_[plane]) + bits;
    }
    if (draws_scanline() && config_.chunky_playfield && config_.aga_bitplane_fetch && !display_.ham &&
        !display_.dual_playfield) {
        cache_chunky_playfield(bits);
    } else {
        // The planar latches advanced while indexed scanout was suspended.
        chunky_indices_valid_ = false;
    }
}

void Chipset::invalidate_chunky_playfield() {
    if (!chunky_indices_valid_) return;
    std::fill_n(shift_count_.begin(), display_.planes, shift_count_[0]);
    chunky_indices_valid_ = false;
}

void Chipset::cache_chunky_playfield(u32 pixels) {
    if (chunky_indices_valid_) {
        const auto end = chunky_indices_.begin() + (display_.hires ? 192 : 128);
        std::move_backward(chunky_indices_.begin(), end - pixels, end);
    } else {
        const u32 remaining = shift_count_[0];
        if (!std::all_of(shift_count_.begin() + 1, shift_count_.begin() + display_.planes,
                         [remaining](u32 count) { return count == remaining; })) return;
        unpack_indexed_group(aga_shift_high_, chunky_indices_.data() + 64, 64);
        if (display_.hires) unpack_indexed_group(aga_shift_older_, chunky_indices_.data() + 128, 64);
        pixels = 64;
    }
    unpack_indexed_group(shift_, chunky_indices_.data(), pixels);
    chunky_indices_valid_ = true;
    ++chunky_playfield_groups_;
}

void Chipset::draw_chunky_playfield(u32* row) {
    constexpr u32 columns_per_clock = 2 * kLoresPixelsPerColourClock;
    const u32 first = hpos_ * columns_per_clock;
    const u32 index_mask = display_.index_mask;
    const u32 palette_xor = config_.aga_palette ? regs_[reg::BPLCON4 >> 1] >> 8 : 0;
    u32 remaining = shift_count_[0];

    // A complete lores clock with a common scroll delay consumes consecutive
    // cached indices. Clipped clocks and the delayed tail need per-pixel checks.
    const auto& body = display_.lores_body[config_.widescreen.enabled];
    const u32 scroll = display_.scroll_pf1;
    if (hpos_ - body.first < body.count && remaining >= kLoresPixelsPerColourClock &&
        remaining - 1 + scroll < 128) {
        const u32 first_x = first / 2;
        u32* pixels = row + (first_x - display_.view_x0) * 2;
        for (u32 i = 0; i < kLoresPixelsPerColourClock; ++i) {
            last_index_ = chunky_indices_[--remaining + scroll] & index_mask;
            pixels[2 * i] = pixels[2 * i + 1] = palette_colour(last_index_ ^ palette_xor);
        }
        last_index_valid_ = true;
        shift_count_[0] = remaining;
        return;
    }

    const u32 first_x = first / 2;
    const u32 last_x = first_x + kLoresPixelsPerColourClock - 1;
    const u32 view_end = display_.view_x0 + display_.view_w;
    const bool word_fetch = display_.lores_word_shifter;
    const u32 word_origin = display_.word_shifter_origin;
    if ((last_x < display_.view_x0 || first_x >= view_end) &&
        (!word_fetch || last_x < word_origin)) return;

    const u32 history = display_.hires ? 192 : 128;
    const u32 background = palette_colour(0);
    const u32 word_end = word_origin + 16 * display_.fetched_words;
    const auto pixel_index = [&](u32 offset) -> u32 {
        return offset < history ? chunky_indices_[offset] : 0;
    };
    const u32 columns_per_pixel = display_.hires ? 1 : 2;
    for (u32 hires_x = first; hires_x < first + columns_per_clock; hires_x += columns_per_pixel) {
        const u32 x = hires_x / 2;
        const bool in_view = x >= display_.view_x0 && x < view_end;
        const bool in_window = config_.widescreen.enabled || (x >= display_.diw_start_x && x < display_.diw_stop_x);
        const bool render = in_view && in_window;
        const bool advance = word_fetch ? x >= word_origin : render;
        if (advance) {
            last_index_valid_ = remaining != 0;
            last_index_ = 0;
            if (remaining) {
                --remaining;
                const u32 even = pixel_index(remaining + display_.scroll_pf1);
                const u32 odd = pixel_index(remaining + display_.scroll_pf2);
                last_index_ = ((even & 0x55) | (odd & 0xaa)) & index_mask;
            } else if (word_fetch && x >= word_end) {
                // Delayed pixels can remain after the last unshifted bit.
                const u32 past_end = x - word_end;
                if (past_end < display_.scroll_pf1) {
                    last_index_ = pixel_index(display_.scroll_pf1 - past_end - 1) & 0x55;
                    last_index_valid_ = true;
                }
                if (display_.planes > 1 && past_end < display_.scroll_pf2) {
                    last_index_ |= pixel_index(display_.scroll_pf2 - past_end - 1) & 0xaa;
                    last_index_valid_ = true;
                }
                last_index_ &= index_mask;
            }
        }
        if (in_view) {
            const u32 colour = render && advance && last_index_valid_
                ? palette_colour(last_index_ ^ palette_xor) : background;
            const u32 column = hires_x - display_.view_x0 * 2;
            row[column] = colour;
            if (columns_per_pixel == 2) row[column + 1] = colour;
        }
    }
    shift_count_[0] = remaining;
}

void Chipset::shift_out_pixels() {
    if (vpos_ < display_.view_y0 || vpos_ >= display_.view_y0 + display_.view_h) return;
    if (frame_.pixels.empty()) return;

    const u32 y = vpos_ - display_.view_y0;
    u32* row = frame_.line(y);
    if (chunky_indices_valid_) {
        if (frame_.width == 2 * display_.view_w) {
            draw_chunky_playfield(row);
            render_sprites_for_line();
            return;
        }
        invalidate_chunky_playfield();
    }
    const u32 fb_width = frame_.width;
    const u32 view_start = display_.view_x0 * 2;

    const u32 background = palette_colour(0);
    const bool aga_lores_word_fetch = display_.lores_word_shifter;
    // With 16-bit AGA fetches, round the end of the first eight-slot unit
    // up to a unit boundary. DIW only clips the shifter's output.
    const u32 first_shifter_pixel = display_.word_shifter_origin;
    const u32 end_shifter_pixel = first_shifter_pixel + 16 * display_.fetched_words;

    // Work in hires units throughout: four per colour clock. A lores pixel
    // occupies two of them and consumes one bitplane bit; a hires pixel
    // occupies one and consumes one.
    for (u32 i = 0; i < 4; ++i) {
        const u32 hires_x = hpos_ * 4 + i;
        const u32 lores_x = hires_x / 2;

        const bool in_view = hires_x >= view_start && hires_x < view_start + fb_width;
        const bool inside_diw = lores_x >= display_.diw_start_x &&
                                lores_x < display_.diw_stop_x;
        const bool widened = config_.widescreen.enabled && !inside_diw;
        const bool display_pixel = inside_diw || widened;
        const bool clock_shifter = aga_lores_word_fetch ? lores_x >= first_shifter_pixel : in_view && display_pixel;

        u32 colour = background;
        u32 index = 0;
        bool have_pixel = false;

        // In lores the same bitplane pixel covers both halves, so it is only
        // shifted out on the first of them.
        const bool new_pixel = display_.hires || ((hires_x & 1) == 0);

        if (clock_shifter && display_.planes > 0) {
            if (new_pixel) {
                for (u32 plane = 0; plane < display_.planes; ++plane) {
                    // The scroll delay is per playfield: even-numbered planes
                    // are playfield one, odd ones playfield two. Delaying means
                    // reading further back in the shift register, towards data
                    // fetched earlier, which is why the index goes up.
                    const u32 scroll = ((plane & 1) == 0) ? display_.scroll_pf1
                                                          : display_.scroll_pf2;
                    u32 bit_index;
                    if (shift_count_[plane] != 0) {
                        bit_index = shift_count_[plane] - 1 + scroll;
                    } else {
                        // The scroll delay can leave final bits in the latch
                        // after all unshifted pixels have elapsed.
                        const u32 delayed_end = end_shifter_pixel + scroll;
                        if (!aga_lores_word_fetch || !display_.fetched_words
                                || lores_x < end_shifter_pixel || lores_x >= delayed_end)
                            continue;
                        bit_index = delayed_end - lores_x - 1;
                    }
                    // Beyond the register is data that was never fetched: the
                    // pixels a scroll pulls in at the left edge before the
                    // game's extra fetch word arrives.
                    u32 bit = 0;
                    if (bit_index < 64) bit = (shift_[plane] >> bit_index) & 1u;
                    else if (config_.aga_bitplane_fetch && bit_index < 128)
                        bit = (aga_shift_high_[plane] >> (bit_index - 64)) & 1u;
                    else if (config_.aga_bitplane_fetch && display_.hires && bit_index < 192)
                        bit = (aga_shift_older_[plane] >> (bit_index - 128)) & 1u;
                    index |= bit << plane;
                    have_pixel = true;
                }
                for (u32 plane = 0; plane < display_.planes; ++plane)
                    if (shift_count_[plane] > 0) --shift_count_[plane];
                last_index_ = index;
                last_index_valid_ = have_pixel;
            } else {
                index = last_index_;
                have_pixel = last_index_valid_;
            }
        }

        if (!in_view) continue;
        const u32 fb_x = hires_x - view_start;
        if (display_pixel && have_pixel) {
            if (display_.ham && display_.planes >= 6) {
                // HAM: the top two bits select hold-and-modify behaviour.
                const u32 control = (index >> 4) & 3;
                const u32 value = index & 0x0f;
                if (lores_x == display_.view_x0) ham_previous_ = regs_[reg::COLOR00 >> 1];
                u16 rgb = ham_previous_;
                switch (control) {
                case 0: rgb = regs_[(reg::COLOR00 + (index & 0x0f) * 2) >> 1]; break;
                case 1: rgb = static_cast<u16>((rgb & 0x0ff0) | value); break;        // blue
                case 2: rgb = static_cast<u16>((rgb & 0x00ff) | (value << 8)); break; // red
                default: rgb = static_cast<u16>((rgb & 0x0f0f) | (value << 4)); break;// green
                }
                ham_previous_ = rgb;
                colour = expand_colour(rgb);
            } else if (display_.dual_playfield) {
                // Playfield one takes the odd planes, playfield two the even.
                u32 pf1 = 0, pf2 = 0;
                for (u32 plane = 0; plane < display_.planes; ++plane) {
                    const u32 bit = (index >> plane) & 1u;
                    if ((plane & 1) == 0) pf1 |= bit << (plane / 2);
                    else pf2 |= bit << (plane / 2);
                }
                const bool pf2_in_front = (regs_[reg::BPLCON2 >> 1] & 0x0040) != 0;
                if (pf2_in_front) index = pf2 ? (pf2 + 8) : pf1;
                else index = pf1 ? pf1 : (pf2 ? pf2 + 8 : 0);
                colour = palette_colour(index);
            } else {
                if (config_.aga_palette) index ^= regs_[reg::BPLCON4 >> 1] >> 8;
                colour = palette_colour(index);
            }
        }

        row[fb_x] = colour;
    }

    // Sprites are drawn over the playfield the beam has just produced.
    render_sprites_for_line();
}

void Chipset::render_sprites_for_line() {
    if (sprite_row_dirty_) prepare_sprite_row();

    // A register write can repaint the current opaque sprite pixels in the
    // prefix already scanned. A steady clock composites only new pixels.
    constexpr u32 columns_per_clock = 2 * kLoresPixelsPerColourClock;
    const u32 current = hpos_ * columns_per_clock;
    const u32 origin = display_.view_x0 * 2;
    const bool repaint = sprite_row_dirty_ || sprite_palette_dirty_;
    sprite_row_dirty_ = sprite_palette_dirty_ = false;
    if (sprite_row_first_ >= sprite_row_end_) return;
    const u32 first = std::max({repaint ? 0u : current, origin, sprite_row_first_});
    const u32 end = std::min({current + columns_per_clock, sprite_row_end_, origin + frame_.width});
    if (first >= end) return;

    u32* row = frame_.line(vpos_ - display_.view_y0);
    for (u32 x = first; x < end; ++x) {
        const u32 index = sprite_indices_[x];
        if (index == 0) continue;
        row[x - origin] = palette_colour(index);
    }
}

void Chipset::prepare_sprite_row() {
    // CPU-armed pixels are visible independently of sprite DMA.
    sprite_indices_.fill(0);
    sprite_row_first_ = static_cast<u32>(sprite_indices_.size());
    sprite_row_end_ = 0;
    const u16 sprite_banks = regs_[reg::BPLCON4 >> 1];
    const bool hires = config_.aga_palette && (regs_[reg::BPLCON3 >> 1] & 0x00c0) == 0x0080;
    const u32 columns_per_pixel = hires ? 1 : 2;
    const auto origin = [&](const Sprite& sprite) {
        // DIW_DDF_OFFSET places the sprite one lores pixel right of the
        // planar origin. AGA also supplies the half-lores position bit.
        const u32 half_pixel = config_.aga_palette ? (sprite.ctl >> 4) & 1 : 0;
        return 2 * (sprite.x + 1) + half_pixel;
    };
    const auto sample = [&](const Sprite& sprite, u32 x) -> u32 {
        const u32 bit = (x - origin(sprite)) / columns_per_pixel;
        if (!sprite.armed || bit >= 16) return 0;
        const u32 shift = 15 - bit;
        return ((sprite.data_b >> shift) & 1u) * 2 + ((sprite.data_a >> shift) & 1u);
    };

    // Original drawing.c selects the lowest nontransparent sprite pair,
    // then the lowest nontransparent channel within that pair. Paint back
    // to front so a lower-numbered channel wins without hiding transparency.
    for (u32 remaining = 8; remaining > 0; --remaining) {
        const u32 i = remaining - 1;
        const Sprite& sprite = sprites_[i];
        if (!sprite.armed) continue;
        const bool attached = sprites_[i | 1].attached;
        const u32 bank_shift = (attached || (i & 1)) ? 0 : 4;
        const u32 palette_base = config_.aga_palette ? ((sprite_banks >> bank_shift) & 15u) * 16 : 16;
        const u32 pair_offset = attached ? 0 : (i / 2) * 4;
        const u32 first = origin(sprite);
        const u32 end = std::min(first + 16 * columns_per_pixel,
                                 static_cast<u32>(sprite_indices_.size()));
        for (u32 x = first; x < end; ++x) {
            u32 value = sample(sprite, x);
            if (value == 0) continue;   // transparent
            if (attached) {
                const u32 partner = sample(sprites_[i ^ 1], x);
                value = (i & 1) ? (value << 2) | partner : (partner << 2) | value;
            }

            sprite_indices_[x] = static_cast<u8>(palette_base + pair_offset + value);
            sprite_row_first_ = std::min(sprite_row_first_, x);
            sprite_row_end_ = std::max(sprite_row_end_, x + 1);
        }
    }
}

void Chipset::sprite_compare_dma(Sprite& sprite) {
    // Original sprstartstop: display arming and Agnus DMA state differ.
    const u32 blank_end = config_.standard == VideoStandard::Pal ? 26 : 21;
    if (vpos_ <= blank_end) return;
    if (vpos_ == sprite.start_line) sprite.dma_active = true;
    if (vpos_ == sprite.stop_line) sprite.dma_active = false;
}

void Chipset::latch_sprite_dma() {
    const u16 dmacon = regs_[reg::DMACON >> 1];
    const bool enabled = (dmacon & (DMAF_MASTER | DMAF_SPRITE)) == (DMAF_MASTER | DMAF_SPRITE);
    const u32 blank_end = config_.standard == VideoStandard::Pal ? 26 : 21;

    for (u32 i = 0; i < 8; ++i) {
        Sprite& sprite = sprites_[i];
        if (vpos_ < blank_end) continue;
        const bool controls = vpos_ == blank_end || vpos_ == sprite.stop_line;
        sprite_compare_dma(sprite);
        if (vpos_ == blank_end) sprite.dma_active = false;
        if (!enabled) continue;

        // Original decide_sprites_fetch selects a data pair at VSTART and
        // subsequent active lines, or a control pair at VSTOP/blanking end.
        // This native model remains line-granular; bus-slot conflicts and
        // sub-line register writes require separate qualification.
        if (sprite.dma_active && !controls) {
            sprite.data_a = memory_.peek16(sprite.pointer);
            sprite.data_b = memory_.peek16(sprite.pointer + 2);
            sprite.pointer = (sprite.pointer + 4) & kDmaAddressMask;
            sprite.armed = true;
            continue;
        }

        if (controls) {
            const u16 pos = memory_.peek16(sprite.pointer);
            const u16 ctl = memory_.peek16(sprite.pointer + 2);

            sprite.pos = pos;
            sprite.ctl = ctl;
            sprite.start_line = ((ctl & 0x04) << 6) | ((pos >> 8) & 0xff);
            sprite.stop_line = ((ctl & 0x02) << 7) | ((ctl >> 8) & 0xff);
            sprite.x = ((pos & 0xff) << 1) | (ctl & 1);
            sprite.attached = (ctl & 0x80) != 0;
            sprite.pointer = (sprite.pointer + 4) & kDmaAddressMask;
            sprite.armed = false; // control fetch writes CTL, not DATA
            sprite.dma_active = false;
            sprite_compare_dma(sprite);
        }
    }
}

} // namespace arecomp
