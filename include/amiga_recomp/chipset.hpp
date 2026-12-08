// The Amiga custom chips: Agnus, Denise and Paula, plus the two CIAs
// (AMIGA_RECOMP.md 17-25).
//
// The CPU is recompiled; the hardware is implemented. Everything here is
// asynchronous and driven by one master clock, so raster effects, Copper
// waits, blitter completion and CIA timers all line up with translated code
// executing between them.
#pragma once

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "amiga_recomp/custom_registers.hpp"
#include "amiga_recomp/guest_memory.hpp"
#include "amiga_recomp/runtime.hpp"
#include "amiga_recomp/types.hpp"

namespace arecomp {

// --- timing --------------------------------------------------------------
// The master tick is one 68000 clock cycle. A colour clock is two of those,
// and one colour clock is two lores pixels.
constexpr u32 kColourClocksPerLinePal = 227;
constexpr u32 kColourClocksPerLineNtsc = 227;
constexpr u32 kLinesPerFramePal = 312;
constexpr u32 kLinesPerFrameNtsc = 262;
constexpr u32 kLoresPixelsPerColourClock = 2;
constexpr u32 kCiaTicksPerColourClock = 5;   // the CIA runs at colour clock / 5

struct CiaByteWait {
    u32 before_data;
    u32 after_data;
};

// PAL A1200 profile with the observed E-clock origin and sync phase.
// All inputs and waits use the runtime master clock, not 68020 clock counts.
[[nodiscard]] CiaByteWait a1200_cia_byte_wait(MasterTick request_time) noexcept;

// Native display geometry. The framebuffer is larger than the nominal 320x256
// so that overscan and widescreen extension have somewhere to go.
constexpr u32 kLoresPixelsPerLine = kColourClocksPerLinePal * kLoresPixelsPerColourClock;
constexpr u32 kMaxFramebufferWidth = kLoresPixelsPerLine;   // 454
constexpr u32 kMaxFramebufferHeight = kLinesPerFramePal;

enum class VideoStandard : u8 { Pal, Ntsc };

// --- widescreen ----------------------------------------------------------
//
// Level 1 of AMIGA_RECOMP.md 37: widen the fetch and display windows so the
// hardware shows more of the game's own bitplane memory.
//
// This only produces correct picture when the game's bitmap is wider than its
// display window, which is true of most side-scrollers: they render a buffer
// a few columns wider than the screen and scroll inside it with BPLCON1 and a
// negative BPL1MOD. Those spare columns are already drawn every frame and are
// simply never displayed. Widening reveals them.
//
// `slack_words()` on the display reports how much room the game's own modulo
// leaves, so a port can ask for what is actually there rather than guessing.
struct WidescreenConfig {
    bool enabled = false;
    // Extra lores pixels to reveal on each side. Rounded down to whole
    // fetch blocks (16 lores pixels in lores, 16 in hires).
    u32 extra_left = 0;
    u32 extra_right = 0;
    // Keep the row stride constant by subtracting the extra fetch from the
    // modulo. Correct whenever the game's bitmap is wider than its display
    // window; without it the picture shears by one row per line.
    bool compensate_modulo = true;
};

struct ChipsetConfig {
    VideoStandard standard = VideoStandard::Pal;
    WidescreenConfig widescreen;
    // Collect a register write log for debugging (AMIGA_RECOMP.md 33).
    bool log_register_writes = false;
    // Preserve deferred timer loads, input pulses and timer IRQ visibility
    // at E-clock boundaries. The caller supplies the CIA bus access phase.
    bool cia_eclock_pipeline = false;
    // Delay CIA requests to Paula by one colour clock, as in the exact core.
    bool cia_paula_irq_delay = false;
    // AGA palette registers and indexed colour output.
    bool aga_palette = false;
    // AGA bitplane fetch widths, address lanes and modulo arithmetic.
    bool aga_bitplane_fetch = false;
    // Convert AGA indexed fetches to chunky pixels in groups.
    bool chunky_playfield = false;
    // Track the long-field bit and preserve the full raster width for
    // interlaced fields that set different display windows for their bands.
    bool interlaced_fields = false;
};

enum class ChipsetStateLoad { Complete, AllowLegacyRegisters };

// Ordinary two-button/analog ports only: CD32, dongles and lightpen muxes
// require separate models. inputdevice.c cap_check/POTGO own these transitions.
struct PotAxisState {
    u16 capacitor = 0, target = 128;
    u8 counter = 0, phase = 0; // 0 stopped, 1 discharge delay, 2 measurement
    bool analog = false, digital = false, pressed = false;
};
struct PotPortState {
    std::array<PotAxisState, 2> axes;
    bool mouse = false, gamepad_pullup = false;
};
struct PotInputState {
    std::array<PotPortState, 2> ports;
    u16 latch = 0;
    bool mouse_pullup = true;
};

struct ChipsetClockOrigin {
    MasterTick cpu_ticks = 0;
    u32 vpos = 0, hpos = 0;
    u32 cia_colour_clock_phase = 0;
    bool long_frame = true;
};

struct RegisterWrite {
    MasterTick time = 0;
    u32 offset = 0;
    u16 value = 0;
    u16 vpos = 0;
    u16 hpos = 0;
    bool from_copper = false;
};

// One rendered frame: 12-bit Amiga colours expanded to 32-bit RGBA.
struct Framebuffer {
    u32 width = 0;
    u32 height = 0;
    std::vector<u32> pixels;
    // Two rows per scanline when a presenter weaves interlaced fields.
    u32 rows_per_scanline = 1;

    void resize(u32 w, u32 h) {
        width = w;
        height = h;
        pixels.assign(static_cast<std::size_t>(w) * h, 0xff000000u);
    }
    [[nodiscard]] u32* line(u32 y) { return pixels.data() + static_cast<std::size_t>(y) * width; }
};

// Native Paula channel state; owned by Chipset, exposed read-only to observers.
struct PaulaChannelState {
    u32 location = 0;
    u32 pointer = 0; // Next byte in the DMA stream. An odd pointer uses the latched word.
    u16 length = 1;
    u32 words_left = 0;
    u16 period = 1;
    u16 volume = 0;
    s32 counter = 0;
    u16 sample = 0;
    bool dma_on = false;
    s8 output = 0;
};

class Chipset final : public HardwareModel, public MmioDevice {
public:
    Chipset(GuestMemory& memory, Runtime& runtime, ChipsetConfig config = {});

    // --- MmioDevice ------------------------------------------------------
    u8 read8(u32 addr) override;
    u16 read16(u32 addr) override;
    void write8(u32 addr, u8 value) override;
    void write16(u32 addr, u16 value) override;

    // --- HardwareModel ---------------------------------------------------
    void run_until(MasterTick target) override;
    // Advance the CPU attached to this chipset through the normal sync boundary.
    void advance_cpu_cycles(M68kState& cpu, u32 cycles);
    // Advance polling code with deferred RAM writes. On visible scanlines,
    // the caller supplies the write range for the bitplane DMA overlap check.
    // Return at the first instruction boundary with an eligible IRQ or
    // before a device can observe the deferred writes.
    u32 advance_scanout_poll(M68kState& cpu, u32 instruction_ticks, u32 minimum, u32 limit,
                            GuestAddr write_address = 0, u32 write_size = 0);
    [[nodiscard]] u8 pending_interrupt_level() const override { return pending_level_; }
    u32 acknowledge_interrupt(u8 level) override;
    [[nodiscard]] MasterTick next_event_time() const override;

    // Maps this chipset into the guest address space at $DFF000 and $BFxxxx.
    void map(GuestMemory& memory);
    // Explicit CPU byte transactions. The caller advances up to the original
    // access request and attaches this chipset as the runtime's hardware.
    u8 read_a1200_cia_byte(M68kState& cpu, u32 address);
    void write_a1200_cia_byte(M68kState& cpu, u32 address, u8 value);
    // Step a generated one-instruction block with ordered CIA byte requests.
    // The caller supplies the request times. Other memory accesses are untimed.
    void step_a1200_cia_fragment(M68kState& cpu, std::span<const A1200CiaByteRequest> requests);

    // --- observation -----------------------------------------------------
    [[nodiscard]] const Framebuffer& framebuffer() const { return frame_; }
    [[nodiscard]] u64 chunky_playfield_groups() const { return chunky_playfield_groups_; }
    // Absolute raster position in hires columns and physical scanlines.
    [[nodiscard]] std::array<u32, 2> framebuffer_origin() const {
        return {display_.view_x0 * 2, display_.view_y0};
    }
    [[nodiscard]] u64 frames_completed() const { return frames_; }
    [[nodiscard]] u32 vpos() const { return vpos_; }
    [[nodiscard]] u32 hpos() const { return hpos_; }
    [[nodiscard]] MasterTick current_time() const { return now_; }
    [[nodiscard]] const std::vector<RegisterWrite>& register_log() const { return log_; }
    void clear_register_log() { log_.clear(); }
    // Host validation runs before any CPU/Copper register-write side effects.
    // It is host policy, excluded from machine snapshots like on_frame_.
    using RegisterWriteGuard = std::function<void(u32, u16, bool)>;
    RegisterWriteGuard exchange_register_write_guard(RegisterWriteGuard guard) {
        guard.swap(before_register_write_);
        return guard;
    }

    // Raw register file, for tests and the debugger. Reading it is not the
    // same as a guest read, which may have side effects.
    [[nodiscard]] u16 peek_register(u32 offset) const { return regs_[(offset & 0x1fe) >> 1]; }
    [[nodiscard]] const std::array<u32, 256>& aga_colour_registers() const { return aga_colours_; }

    // Called once per completed frame, for the platform backend.
    void set_frame_callback(std::function<void(const Framebuffer&)> fn) {
        on_frame_ = std::move(fn);
    }
    // Optional scanout crop for a presenter that draws part of the picture
    // itself. Set the half-open beam line range at a field boundary.
    // Bitplane DMA and guest registers still run across the whole field.
    // A past-last line of zero enables the complete raster.
    // Enable discard when the crop is fixed through the rest of the field.
    // Cropped fetches then update DMA pointers and modulo accounting only.
    void set_scanout_range(u32 first, u32 past_last, bool discard_cropped_bitplane_data = false) {
        scanout_first_line_ = past_last ? first : 0;
        scanout_line_count_ = past_last ? past_last - std::min(first, past_last)
                                       : std::numeric_limits<u32>::max();
        discard_cropped_bitplane_data_ = discard_cropped_bitplane_data;
    }
    void set_scanout_end_line(u32 line, bool discard_cropped_bitplane_data = false) {
        set_scanout_range(0, line, discard_cropped_bitplane_data);
    }

    // --- machine state (AMIGA_RECOMP.md 39) --------------------------------
    // A snapshot is memory *and* machine state. Restoring guest RAM without
    // the custom chips leaves the Copper pointing at address zero, DMA and
    // interrupts disabled, and the display unprogrammed -- a machine the game
    // never expects to find itself on.
    bool save_state(const std::string& path) const;
    // Full modeled state is required by default. Historical ARCS v1 imports
    // must explicitly opt into their narrower register/display-only scope.
    bool load_state(const std::string& path,
                    ChipsetStateLoad mode = ChipsetStateLoad::Complete);
    // Import the original AGAC component and the two palette selector words.
    bool import_original_aga_palette(std::span<const u8> agac, u16 bplcon2, u16 bplcon3);

    // Component-only import of uncompressed save_cia/KEYB payloads from the
    // boundary-preserving original core. Requires cold native hardware,
    // stopped timers and empty serial/input pipelines. No clock, disk pins,
    // custom interrupt requests or other device state is inferred or replayed.
    // Unsupported state is refused atomically; this is not an ARCS conversion.
    bool import_quiescent_original_cias(const std::vector<u8>& cia_a,
                                        const std::vector<u8>& cia_b,
                                        const std::vector<u8>& keyboard);
    // Post-original-restore OCS sprite component, not live DMA checkpoint
    // reconstruction. restore_custom_sprite clears DMA, then SPRxCTLPOS
    // compares at the original beam line. Active starts are not supported.
    bool import_restored_original_ocs_sprites(
        const std::array<std::vector<u8>, 8>& channels, u32 original_vpos);
    // Install only the explicit modeled clock/beam origin on cold hardware.
    // Other device pipelines, event queues and framebuffer are untouched.
    bool import_clock_origin(const ChipsetClockOrigin& origin);
    // Compact OCS CHIP backing-register bank only, without MMIO replay.
    // Omitted audio/sprite banks and all device pipelines remain untouched.
    // An explicit CPU SR may admit already-latched requests only when every
    // enabled interrupt is masked. No original IRQ delivery delay is inferred.
    bool import_original_ocs_register_bank(const std::vector<u8>& compact_chip,
                                           std::optional<u16> masked_cpu_sr = std::nullopt);
    // Idle current BLTX component: zero status and old A/B words only.
    // Active work, queued pipe actions and delayed completion IRQs refuse.
    bool import_original_idle_blitter(const std::vector<u8>& bltx);
    // Current AUDx idle, zero-volume, DMA-off subset. No PCM/filter history.
    bool import_original_silent_idle_audio(const std::array<std::vector<u8>, 4>& channels);
    bool restore_active_audio_dma(const std::array<PaulaChannelState, 4>& channels);
    // Called once per colour clock after updating the four DMA streams.
    void set_audio_clock_callback(std::function<void(const std::array<PaulaChannelState, 4>&)> fn) {
        on_audio_clock_ = std::move(fn);
        audio_next_event_ = now_;
    }
    // Deliver constant output and volume over a span of colour clocks.
    // Spans end on a sample or volume change and at each field boundary.
    // A samples-only callback uses its arguments and host state. It can run
    // during a polling batch with guest RAM and CIA counters still deferred.
    enum class AudioSpanAccess { unrestricted, samples_only };
    void set_audio_span_callback(std::function<void(const std::array<PaulaChannelState, 4>&, u32)> fn,
                                 AudioSpanAccess access = AudioSpanAccess::unrestricted);
    // Explicit supported pot profile/state, installed without MMIO on cold hardware.
    bool import_pot_input(const PotInputState& state);
    [[nodiscard]] const PotInputState& pot_input_state() const { return pot_input_; }
    // JOYGET/JOYSET counter words only. External buttons and pot state are separate.
    bool import_original_joy_counters(const std::array<u16, 2>& counters);
    // Early vertical blank before DDF: display fields/pointers only, no pixels,
    // Copper reset, sprite DMA, IRQ, clock or mid-line shifter reconstruction.
    bool import_original_ocs_blank_display(const std::vector<u8>& compact_chip,
                                           u32 original_vpos, u32 original_hpos);
    [[nodiscard]] const std::array<u32, 8>& bitplane_pointers() const { return bpl_pointer_; }
    [[nodiscard]] const PaulaChannelState& audio_channel_state(unsigned channel) const {
        materialize_audio_counters(now_);
        // A caller may hold this reference across subsequent clock advances.
        audio_counters_observed_ = true;
        audio_next_event_ = now_;
        return audio_.at(channel);
    }
    // Normalize an unfired original COP_wait1 with no pending pipe actions
    // into a modeled WAIT. Not an active-fetch or cycle-phase conversion.
    bool import_original_future_copper_wait(const std::vector<u8>& chsl,
                                           u32 original_vpos, u32 original_hpos);

    // --- disk ------------------------------------------------------------
    // Insert a raw ADF. The chipset builds MFM track images from it on demand,
    // so a game's own trackloader reads it exactly as it would a real disk
    // (AMIGA_RECOMP.md 4.3).
    void insert_disk(std::vector<u8> adf);
    void eject_disk();
    [[nodiscard]] bool disk_inserted() const { return !disk_.image.empty(); }
    [[nodiscard]] u32 disk_cylinder() const { return disk_.cylinder; }
    [[nodiscard]] u64 disk_reads() const { return disk_.reads; }
    [[nodiscard]] u64 disk_index_pulses() const { return disk_.index_pulses; }

    // --- input -----------------------------------------------------------
    // Joystick/mouse port state, as JOY0DAT/JOY1DAT and the fire buttons in
    // CIA-A PRA (AMIGA.md, input).
    void set_joystick(unsigned port, bool up, bool down, bool left, bool right,
                      bool fire);
    // Relative mouse movement and buttons. Port 0 is where the mouse lives,
    // and a game reads JOY0DAT as a pair of counters rather than as
    // directions, so movement has to accumulate.
    void set_mouse(int dx, int dy, bool left_button, bool right_button);
    void set_key(u8 raw_code, bool pressed);

    // --- widescreen ------------------------------------------------------
    [[nodiscard]] WidescreenConfig& widescreen() { return config_.widescreen; }
    // How many extra words per line the game's own modulo leaves available,
    // per playfield. Negative means the game is already fetching everything
    // its bitmap holds, so widening would shear the picture.
    [[nodiscard]] int slack_words(unsigned playfield) const;

    // What the extension actually came to, in lores pixels, after rounding to
    // whole fetch blocks and clamping to the scan line. A request is not a
    // promise: a PAL line holds 454 lores pixels in total, and a game whose
    // display window already reaches the end of the line has nowhere to grow.
    [[nodiscard]] u32 applied_extra_left() const { return display_.extra_left_px; }
    [[nodiscard]] u32 applied_extra_right() const { return display_.extra_right_px; }

    // --- blitter ---------------------------------------------------------
    [[nodiscard]] bool blitter_busy() const { return blitter_.active; }
    [[nodiscard]] std::array<u16, 2> blitter_shift_history() const {
        return {blitter_.hold_a, blitter_.hold_b};
    }
    [[nodiscard]] u32 copper_instruction_pointer() const { return copper_.pc; }
    [[nodiscard]] bool copper_waiting() const { return copper_.waiting; }

private:
    // Explicit wire fields; never persist host object layout or attachments.
    template<class Self, class Archive>
    static bool transfer_state(Self& state, Archive& archive);
    void swap_state(Chipset& other) noexcept;

    // --- register file ---------------------------------------------------
    u16 read_register(u32 offset);
    void write_register(u32 offset, u16 value, bool from_copper);

    // --- interrupts ------------------------------------------------------
    void update_interrupts();
    void raise_interrupt(u16 bits);
    void request_cia_interrupt(u16 line);

    // --- beam / scheduling ----------------------------------------------
    template<bool Polling = false, bool DeferCia = false, bool DrawPixels = false>
    void step_colour_clock();
    template<bool DeferCia, bool DrawPixels>
    void run_poll_scanline(u32 stop, u32 stride, u8 interrupt_mask);
    void begin_line();
    void end_line();
    void begin_frame();

    // --- copper ----------------------------------------------------------
    void strobe_copper(u32 offset);
    void copper_reset(u32 address);
    void copper_step();
    void schedule_copper_wait();
    [[nodiscard]] bool copper_inactive_until_line_end() const;
    // Earliest slot that can satisfy the fetched WAIT on the current line.
    // Recomputed from the beam and Copper state on snapshot restore.
    u32 copper_wait_hpos_ = 0;

    // --- bitplanes / display --------------------------------------------
    [[nodiscard]] u16 read_aga_colour(u32 slot) const;
    void write_aga_colour(u32 slot, u16 value);
    [[nodiscard]] u32 palette_colour(u32 index) const;
    void recompute_display_window();
    void configure_frame_view();
    void update_shifter_bounds();
    void schedule_bitplane_fetch(u32 first_clock);
    [[nodiscard]] bool bitplane_reads_disjoint(u32 stop, GuestAddr address, u32 size) const;
    void step_bitplane_fetch(bool dma_enabled);
    void fetch_bitplane_words(u32 words);
    [[nodiscard]] u32 bitplane_fetch_words() const;
    [[nodiscard]] u32 bitplane_dma_planes() const;
    void shift_out_pixels();
    [[nodiscard]] bool draws_scanline() const {
        return vpos_ - scanout_first_line_ < scanout_line_count_;
    }
    u32 scanout_first_line_ = 0;
    u32 scanout_line_count_ = std::numeric_limits<u32>::max();
    bool discard_cropped_bitplane_data_ = false;
    // Derived from the current line and display registers after a state load.
    u32 bitplane_fetch_hpos_ = 0;
    void invalidate_chunky_playfield();
    void cache_chunky_playfield(u32 pixels);
    void draw_chunky_playfield(u32* row);
    void render_sprites_for_line();
    void prepare_sprite_row();
    void latch_sprite_dma();

    // --- blitter ---------------------------------------------------------
    void blitter_start();
    void blitter_run();
    u16 blitter_minterm(u16 a, u16 b, u16 c) const;

    // --- audio / cia -----------------------------------------------------
    [[nodiscard]] static u16 audio_dma_channels(u16 control);
    [[nodiscard]] bool audio_reads_disjoint(u32 clocks, GuestAddr address, u32 size) const;
    void audio_step();
    void materialize_audio_counters(MasterTick end) const;
    void flush_audio_span(MasterTick end);
    void cia_step();

    // --- disk ------------------------------------------------------------
    void disk_write_ciab_prb(u8 value);
    [[nodiscard]] u8 disk_status_bits() const;
    void disk_start_dma();
    void disk_step();
    void disk_build_track();
    [[nodiscard]] bool disk_spinning() const {
        return disk_.motor && disk_.selected && !disk_.image.empty();
    }
    void clock_disk_index();

    GuestMemory& memory_;
    Runtime& runtime_;
    ChipsetConfig config_;

    std::array<u16, 256> regs_{};   // $DFF000..$DFF1FF, word indexed

    // Beam position.
    u32 hpos_ = 0;                  // colour clocks within the line
    u32 vpos_ = 0;
    u32 lines_per_frame_ = kLinesPerFramePal;
    bool long_field_ = true;
    u32 colour_clocks_per_line_ = kColourClocksPerLinePal;
    MasterTick now_ = 0;            // master time already simulated
    u64 frames_ = 0;
    u32 cia_divider_ = 0;

    // Interrupts.
    u8 pending_level_ = 0;
    u16 cia_paula_pending_ = 0;

    // Copper.
    struct Copper {
        u32 pc = 0;
        bool enabled = false;
        bool waiting = false;
        bool wait_blitter = false;
        u16 wait_vpos = 0;
        u16 wait_hpos = 0;
        u16 wait_mask_v = 0;
        u16 wait_mask_h = 0;
        bool skip_next = false;
        u32 cycle = 0;              // colour clocks until the next fetch
    } copper_;

    // Display state for the current line.
    struct Display {
        u32 diw_start_x = 129;      // lores pixels
        u32 diw_stop_x = 449;
        u32 diw_start_y = 44;
        u32 diw_stop_y = 244;
        u32 ddf_start = 0x38;       // colour clocks
        u32 ddf_stop = 0xd0;
        u32 fetch_words = 0;        // words per plane per line
        bool hires = false;
        u32 planes = 0;
        bool ham = false;
        bool dual_playfield = false;
        u32 scroll_pf1 = 0;         // lores pixels of delay from BPLCON1
        u32 scroll_pf2 = 0;
        bool fetching = false;
        u32 fetched_words = 0;
        u32 next_fetch_hpos = 0;
        u32 out_x = 0;              // framebuffer column being written

        // The rectangle actually rendered, fixed at the start of each frame
        // so the framebuffer does not resize under a mid-frame DIW change.
        // With widescreen enabled this is wider than the game's own window.
        u32 view_x0 = 0;
        u32 view_y0 = 0;
        u32 view_w = 0;
        u32 view_h = 0;
        // Derived from the live display registers and the current frame view.
        u32 word_shifter_origin = 0;
        u32 index_mask = 0;
        bool lores_word_shifter = false;
        struct ClockSpan {
            u32 first = 0;
            u32 count = 0;
        };
        std::array<ClockSpan, 2> lores_body{}; // regular and widened views
        // Extra words fetched per plane per line because of the widened
        // window, and the modulo correction that keeps the row stride intact.
        u32 extra_words = 0;
        // The extension actually applied, in lores pixels. Rounded to whole
        // fetch blocks so that the fetch window and the view agree; asking for
        // 40 extra pixels in lores gets 32.
        u32 extra_left_px = 0;
        u32 extra_right_px = 0;
        // Words gained on the left. The bitplane pointers must walk back by
        // this much each frame, or the left margin shows the columns that
        // belong on the right.
        u32 extra_left_words = 0;
    } display_;

    std::array<u32, 8> bpl_pointer_{};   // working pointers, reloaded per frame
    std::array<u64, 8> shift_{};         // per-plane pixel shift registers
    std::array<u64, 8> aga_shift_high_{}; // earlier pixels retained across wide fetches
    std::array<u64, 8> aga_shift_older_{}; // hires delay can cross two fetch boundaries
    // An active indexed cache keeps its shared shifter position in slot zero.
    std::array<u32, 8> shift_count_{};
    // Indexed DMA history covers two 64-pixel groups in lores and three in hires.
    std::array<u8, 192> chunky_indices_{};
    bool chunky_indices_valid_ = false;
    u64 chunky_playfield_groups_ = 0;
    // The pixel most recently shifted out, so a lores pixel can cover both of
    // its hires halves without consuming twice.
    u32 last_index_ = 0;
    bool last_index_valid_ = false;
    u16 ham_previous_ = 0;               // hold-and-modify running colour
    static constexpr u32 kAgaGenlock = 0x80000000u;
    static constexpr u32 kAgaRgb = 0x00ffffffu;
    std::array<u32, 256> aga_colours_{};  // AGAC layout, including the genlock bit

    // Sprites.
    struct Sprite {
        u32 pointer = 0;
        u16 pos = 0;
        u16 ctl = 0;
        u16 data_a = 0;
        u16 data_b = 0;
        bool armed = false;
        bool dma_active = false;
        u32 start_line = 0;
        u32 stop_line = 0;
        u32 x = 0;
        bool attached = false;
    };
    std::array<Sprite, 8> sprites_{};
    std::array<u8, kLoresPixelsPerLine * 2> sprite_indices_{};
    u32 sprite_row_first_ = kLoresPixelsPerLine * 2;
    u32 sprite_row_end_ = 0;
    bool sprite_row_dirty_ = true;
    bool sprite_palette_dirty_ = false;
    void sprite_compare_dma(Sprite& sprite);

    // Blitter.
    struct Blitter {
        bool active = false;
        u32 width = 0;     // words per row
        u32 height = 0;
        u32 x = 0, y = 0;
        u32 pt[4]{};       // A, B, C, D
        s16 mod[4]{};
        u16 dat[4]{};
        u16 hold_a = 0, hold_b = 0;
        u32 a_shift = 0, b_shift = 0;
        bool descending = false;
        bool fill_enabled = false;
        bool fill_carry = false;
        bool line_mode = false;
        bool any_nonzero = false;
        u64 cycles_remaining = 0;
    } blitter_;

    using AudioChannel = PaulaChannelState;
    mutable std::array<AudioChannel, 4> audio_{};
    // The counters include all clocks strictly before this boundary.
    mutable MasterTick audio_counters_until_ = 0;
    mutable bool audio_counters_observed_ = false;
    mutable MasterTick audio_next_event_ = 0;
    std::function<void(const std::array<AudioChannel, 4>&)> on_audio_clock_;
    std::function<void(const std::array<AudioChannel, 4>&, u32)> on_audio_span_;
    bool audio_span_observes_guest_ = false;
    MasterTick audio_span_begin_ = 0;

    static constexpr u32 kCiaTimerDelayMask = 0x77070707;
    struct CiaTimerPipeline {
        u8 input = 0;
        u32 deferred = 0;
    };

    // CIAs. Only what games actually use: timers, the interrupt they raise,
    // and the port bits carrying joystick fire and the keyboard line.
    struct Cia {
        u8 pra = 0xff, prb = 0xff;
        u8 ddra = 0, ddrb = 0;
        u16 timer_a = 0xffff, timer_b = 0xffff;
        u16 latch_a = 0xffff, latch_b = 0xffff;
        u8 cra = 0, crb = 0;
        u8 icr_mask = 0;
        u8 icr_data = 0;
        u32 tod = 0;
        u32 tod_latch = 0, tod_alarm = 0;
        bool tod_latched = false, tod_running = false;
        bool irq = false;
        CiaTimerPipeline pipeline_a, pipeline_b;
        u8 pending_timer_sources = 0;
    };
    Cia cia_a_{};
    Cia cia_b_{};
    u8 cia_a_sdr_ = 0; // CIAA data latch, written by the CPU and keyboard receiver.

    // Keyboard. SDR reads do not consume a code. Queued codes wait until
    // the game acknowledges through CIA-A CRA serial-output 1->0.
    std::vector<u8> key_queue_;
    bool key_in_flight_ = false;
    void deliver_next_key();

    u8 cia_read(Cia& cia, u32 reg, bool is_a);
    void cia_write(Cia& cia, u32 reg, u8 value, bool is_a);
    void cia_rethink_interrupt(Cia& cia, bool is_a);
    void cia_tod_pulse(Cia& cia, bool is_a);
    void cia_step_eclock(Cia& cia, bool is_a);
    [[nodiscard]] bool cia_can_defer_eclocks(u32 ticks) const;
    void cia_account_eclocks(u32 ticks);
    CiaByteWait begin_a1200_cia_byte(M68kState& cpu, u32 address);

    // Disk. The image is the raw ADF; `track` is the MFM encoding of the
    // currently selected cylinder and head, rebuilt when the head moves.
    struct Disk {
        std::vector<u8> image;
        std::vector<u8> track;     // MFM bytes for the selected track
        u32 track_index = 0xffffffffu;   // which track `track` holds
        u32 cylinder = 0;
        u32 side = 0;
        bool motor = false;
        bool selected = false;
        bool step_line = true;     // /STEP is active low
        // /CHNG is asserted when a disk is swapped and stays asserted until
        // the head steps with a disk in the drive. Loaders step in a loop
        // waiting for exactly that, so getting it wrong hangs them.
        bool change_flag = true;
        bool direction_out = false;
        // DMA in progress.
        bool dma_active = false;
        u32 words_remaining = 0;
        u32 position = 0;          // byte position within the track
        u32 length_written = 0;    // DSKLEN is written twice to arm a transfer
        u16 last_length = 0;
        u64 reads = 0;
        // A spinning drive pulses INDEX once per revolution, which reaches the
        // guest as CIA-B's FLG interrupt. Loaders time their reads against it,
        // so without it they sit in a timeout loop and give up.
        u64 index_countdown = 0;
        u64 index_pulses = 0;
    } disk_;

    // Input.
    u16 joy_dat_[2] = {0, 0};
    bool joy_fire_[2] = {false, false};
    u8 mouse_x_ = 0, mouse_y_ = 0;      // the port 0 quadrature counters
    PotInputState pot_input_;
    void step_pot_inputs(bool hsync);
    void write_potgo(u16 value);

    Framebuffer frame_;
    std::function<void(const Framebuffer&)> on_frame_;
    RegisterWriteGuard before_register_write_;
    std::vector<RegisterWrite> log_;
};

} // namespace arecomp
