// The Copper: a coprocessor that reads its own program from Chip RAM and
// writes custom registers in step with the beam (AMIGA_RECOMP.md 19).
//
// Copper lists are never treated as 68k code (rule 13). They are data the
// hardware interprets, and they are re-read from guest memory every frame, so
// a game that rewrites its list mid-frame behaves as it does on hardware.

#include "amiga_recomp/chipset.hpp"

namespace arecomp {

namespace {

// The Copper compares the beam against a masked target. The vertical mask
// always has its top bit set, so bit 8 of the line counter is never ignored.
bool beam_reached(u32 vpos, u32 hpos, u16 wait_vpos, u16 wait_hpos,
                  u16 mask_v, u16 mask_h) {
    const u32 beam = ((vpos & 0xff) << 8) | (hpos & 0xfe);
    const u32 target = (static_cast<u32>(wait_vpos) << 8) | wait_hpos;
    const u32 mask = (static_cast<u32>(mask_v) << 8) | mask_h;
    return (beam & mask) >= (target & mask);
}

} // namespace

bool Chipset::import_original_future_copper_wait(const std::vector<u8>& raw,
                                               u32 original_vpos, u32 original_hpos) {
    if (now_ || frames_ || raw.size() != 32 || original_vpos >= 256 ||
        original_vpos >= lines_per_frame_ || original_hpos >= colour_clocks_per_line_)
        return false;
    const auto word = [&](unsigned at) { return static_cast<u16>(raw[at] << 8 | raw[at+1]); };
    const auto dword = [&](unsigned at) { return static_cast<u32>(word(at)) << 16 | word(at+2); };
    // COP_wait is already past the comparison; only COP_wait1 is unfired.
    if (dword(0) != 0x02000001 || dword(28) != 8 ||
        (dword(4) & ~0x1ffffeu) || !(word(8) & 1) || (word(10) & 1)) return false;
    for (unsigned at = 12; at < 28; at += 4)
        if (word(at) || word(at+2) > 255) return false;
    const u16 first = word(8), second = word(10);
    Copper imported{};
    imported.pc = dword(4);
    imported.wait_vpos = first >> 8;
    imported.wait_hpos = first & 0xfe;
    imported.wait_mask_v = ((second >> 8) & 0x7f) | 0x80;
    imported.wait_mask_h = second & 0xfe;
    if (beam_reached(original_vpos, original_hpos, imported.wait_vpos,
                     imported.wait_hpos, imported.wait_mask_v, imported.wait_mask_h)) return false;
    imported.enabled = (regs_[reg::DMACON >> 1] & (DMAF_MASTER | DMAF_COPPER)) ==
                       (DMAF_MASTER | DMAF_COPPER);
    if (!imported.enabled) return false;
    imported.waiting = true;
    imported.wait_blitter = !(second & 0x8000);
    // The fetched comparison, not RAM at the prior instruction, owns WAIT.
    // Slot timing is not reconstructed; no instruction can execute while
    // this strictly future comparison remains unmet.
    copper_ = imported;
    schedule_copper_wait();
    return true;
}

void Chipset::copper_reset(u32 address) {
    copper_.pc = address;
    copper_.waiting = false;
    copper_.wait_blitter = false;
    copper_.skip_next = false;
    copper_.cycle = 0;
    copper_wait_hpos_ = 0;
}

void Chipset::schedule_copper_wait() {
    copper_wait_hpos_ = 0;
    if (!copper_.waiting || copper_.cycle) return;

    const u32 mask = (static_cast<u32>(copper_.wait_mask_v) << 8) | copper_.wait_mask_h;
    const u32 target = ((static_cast<u32>(copper_.wait_vpos) << 8) | copper_.wait_hpos) & mask;
    const u32 beam_line = ((vpos_ & 0xff) << 8) & mask;
    const u32 target_line = target & ~0xffu;
    if (beam_line < target_line) copper_wait_hpos_ = colour_clocks_per_line_;
    else if (beam_line == target_line) {
        // Masking the horizontal position can only reduce it. Keep the full
        // comparison at reachable slots because masked positions can wrap.
        copper_wait_hpos_ = target & 0xffu;
    }
}

bool Chipset::copper_inactive_until_line_end() const {
    const u16 enabled = DMAF_MASTER | DMAF_COPPER;
    return copper_wait_hpos_ >= colour_clocks_per_line_ ||
           (regs_[reg::DMACON >> 1] & enabled) != enabled;
}

void Chipset::copper_step() {
    if (copper_.cycle > 0) {
        --copper_.cycle;
        if (copper_.waiting && !copper_.cycle) schedule_copper_wait();
        return;
    }

    if (copper_.waiting) {
        if (copper_.wait_blitter && blitter_.active) return;
        if (!beam_reached(vpos_, hpos_, copper_.wait_vpos, copper_.wait_hpos,
                          copper_.wait_mask_v, copper_.wait_mask_h))
            return;
        copper_.waiting = false;
        copper_.wait_blitter = false;
        copper_wait_hpos_ = 0;
        // The WAIT comparison consumes this slot. The next first-word fetch
        // can cross the end of the line and see the wrapped vertical counter.
        return;
    }

    for (const u32 address : {copper_.pc, copper_.pc + 2})
        if (!memory_.is_ram(address) || memory_.kind_of(address) != RegionKind::Chip)
            throw FatalError{"unowned Copper fetch", address};
    const u16 first = memory_.read16(copper_.pc);
    const u16 second = memory_.read16(copper_.pc + 2);
    copper_.pc = (copper_.pc + 4) & 0x001ffffe;

    // Every Copper instruction occupies two of its slots.
    copper_.cycle = 1;

    if (copper_.skip_next) {
        copper_.skip_next = false;
        return;
    }

    if ((first & 1) == 0) {
        // MOVE: write an immediate to a custom register.
        const u32 offset = first & 0x1fe;
        // Without CDANG the Copper cannot reach the registers below $40.
        const bool cdang = (regs_[reg::COPCON >> 1] & 0x0002) != 0;
        if (offset < 0x40 && !cdang) return;
        write_register(offset, second, true);
        return;
    }

    const u16 wait_vpos = (first >> 8) & 0xff;
    const u16 wait_hpos = first & 0xfe;
    const u16 mask_v = static_cast<u16>(((second >> 8) & 0x7f) | 0x80);
    const u16 mask_h = second & 0xfe;
    const bool blitter_finished_disable = (second & 0x8000) != 0;

    if ((second & 1) == 0) {
        // WAIT. The canonical end-of-list entry, $FFFF/$FFFE, waits for a
        // line that never arrives, which parks the Copper until the next
        // frame restarts it from COP1LC.
        copper_.waiting = true;
        copper_.wait_blitter = !blitter_finished_disable;
        copper_.wait_vpos = wait_vpos;
        copper_.wait_hpos = wait_hpos;
        copper_.wait_mask_v = mask_v;
        copper_.wait_mask_h = mask_h;

        // Keep BFD latched while waiting. Original custom.c's Copper
        // comparison enters COP_bltwait until the blitter is no longer busy.
        return;
    }

    // SKIP: skip the next instruction if the beam is already past the
    // position, and optionally if the blitter has finished.
    const bool reached = beam_reached(vpos_, hpos_, wait_vpos, wait_hpos, mask_v, mask_h);
    const bool blitter_ok = blitter_finished_disable || !blitter_.active;
    if (reached && blitter_ok) copper_.skip_next = true;
}

} // namespace arecomp
