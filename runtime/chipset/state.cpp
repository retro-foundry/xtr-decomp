// Native chipset snapshots. UAE/Engine9000 states require a separate converter.
#include "amiga_recomp/chipset.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <tuple>
#include <type_traits>

namespace arecomp {
namespace {
constexpr u32 kMagic = 0x41524353; // ARCS
constexpr u32 kImmediateCiaVersion = 6;
constexpr u32 kEClockPipelineVersion = 7;
constexpr u32 kCiaPaulaDelayVersion = 8;
constexpr u32 kAgaPaletteVersion = 9;
constexpr u32 kAgaFetchVersion = 10;
constexpr u32 kRasterExtensionVersion = 11;
constexpr std::size_t kMaxStateBytes = 64u * 1024u * 1024u;

// Scalars use their declared width, big endian; bool is exactly 0 or 1.
// No padding, size_t, host pointers, callbacks or object representations appear.
struct Writer {
    std::vector<u8> bytes;
    template<class T> bool field(const T& value) {
        static_assert(std::is_integral_v<T>);
        constexpr std::size_t width = std::is_same_v<T, bool> ? 1 : sizeof(T);
        if (bytes.size() > kMaxStateBytes - width) return false;
        if constexpr (std::is_same_v<T, bool>) {
            bytes.push_back(value ? 1 : 0);
        } else {
            using U = std::make_unsigned_t<T>;
            const U bits = static_cast<U>(value);
            for (std::size_t i = sizeof(T); i != 0; --i)
                bytes.push_back(static_cast<u8>(bits >> ((i - 1) * 8)));
        }
        return true;
    }
    template<class T, std::size_t N> bool field(const std::array<T, N>& values) {
        for (const auto& v : values) if (!field(v)) return false;
        return true;
    }
    template<class T, std::size_t N> bool field(const T (&values)[N]) {
        for (const auto& v : values) if (!field(v)) return false;
        return true;
    }
    template<class T, class F>
    bool sequence(const std::vector<T>& values, std::size_t, F encode) {
        if (values.size() > kMaxStateBytes || !field(static_cast<u32>(values.size()))) return false;
        for (const auto& v : values) if (!encode(v)) return false;
        return true;
    }
    template<class T> bool field(const std::vector<T>& values) {
        return sequence(values, sizeof(T), [this](const T& v) { return field(v); });
    }
    template<class... T> bool operator()(const T&... values) { return (field(values) && ...); }
};

struct Reader {
    const std::vector<u8>& bytes;
    std::size_t pos = 0;
    template<class T> bool field(T& value) {
        static_assert(std::is_integral_v<T>);
        constexpr std::size_t width = std::is_same_v<T, bool> ? 1 : sizeof(T);
        if (bytes.size() - pos < width) return false;
        if constexpr (std::is_same_v<T, bool>) {
            if (bytes[pos] > 1) return false;
            value = bytes[pos++] != 0;
        } else {
            using U = std::make_unsigned_t<T>;
            U bits = 0;
            for (std::size_t i = 0; i < sizeof(T); ++i)
                bits = static_cast<U>((bits << 8) | bytes[pos++]);
            std::memcpy(&value, &bits, sizeof(T));
        }
        return true;
    }
    template<class T, std::size_t N> bool field(std::array<T, N>& values) {
        for (auto& v : values) if (!field(v)) return false;
        return true;
    }
    template<class T, std::size_t N> bool field(T (&values)[N]) {
        for (auto& v : values) if (!field(v)) return false;
        return true;
    }
    template<class T, class F>
    bool sequence(std::vector<T>& values, std::size_t wire_size, F decode) {
        u32 count = 0;
        if (!field(count) || count > (bytes.size() - pos) / wire_size) return false;
        values.resize(count);
        for (auto& v : values) if (!decode(v)) return false;
        return true;
    }
    template<class T> bool field(std::vector<T>& values) {
        return sequence(values, sizeof(T), [this](T& v) { return field(v); });
    }
    template<class... T> bool operator()(T&... values) { return (field(values) && ...); }
};
} // namespace

template<class Self, class Archive>
bool Chipset::transfer_state(Self& s, Archive& a) {
    u8 standard = static_cast<u8>(s.config_.standard);
    if (!a(standard) || standard > static_cast<u8>(VideoStandard::Ntsc)) return false;
    if constexpr (!std::is_const_v<Self>) s.config_.standard = static_cast<VideoStandard>(standard);
    auto& w = s.config_.widescreen;
    if (!a(w.enabled, w.extra_left, w.extra_right, w.compensate_modulo,
           s.config_.log_register_writes, s.regs_, s.hpos_, s.vpos_,
           s.lines_per_frame_, s.colour_clocks_per_line_, s.now_, s.frames_,
           s.cia_divider_, s.pending_level_)) return false;
    auto& c = s.copper_;
    if (!a(c.pc, c.enabled, c.waiting, c.wait_blitter, c.wait_vpos, c.wait_hpos, c.wait_mask_v,
           c.wait_mask_h, c.skip_next, c.cycle)) return false;
    auto& d = s.display_;
    // The wire format stores one shifter position per plane.
    auto shift_counts = s.shift_count_;
    if constexpr (std::is_const_v<Self>) {
        if (s.chunky_indices_valid_)
            std::fill_n(shift_counts.begin(), d.planes, shift_counts[0]);
    }
    if (!a(d.diw_start_x, d.diw_stop_x, d.diw_start_y, d.diw_stop_y,
           d.ddf_start, d.ddf_stop, d.fetch_words, d.hires, d.planes, d.ham,
           d.dual_playfield, d.scroll_pf1, d.scroll_pf2, d.fetching,
           d.fetched_words, d.next_fetch_hpos, d.out_x, d.view_x0, d.view_y0,
           d.view_w, d.view_h, d.extra_words, d.extra_left_px, d.extra_right_px,
           d.extra_left_words, s.bpl_pointer_, s.shift_, shift_counts,
           s.last_index_, s.last_index_valid_, s.ham_previous_)) return false;
    if constexpr (!std::is_const_v<Self>) s.shift_count_ = shift_counts;
    for (auto& v : s.sprites_)
        if (!a(v.pointer, v.pos, v.ctl, v.data_a, v.data_b, v.armed, v.dma_active,
               v.start_line, v.stop_line, v.x, v.attached)) return false;
    auto& b = s.blitter_;
    if (!a(b.active, b.width, b.height, b.x, b.y, b.pt, b.mod, b.dat,
           b.hold_a, b.hold_b, b.a_shift, b.b_shift, b.descending,
           b.fill_enabled, b.fill_carry, b.line_mode, b.any_nonzero,
           b.cycles_remaining)) return false;
    for (auto& v : s.audio_)
        if (!a(v.location, v.pointer, v.length, v.words_left, v.period,
               v.volume, v.counter, v.sample, v.dma_on, v.output)) return false;
    const auto cia = [&a](auto& v) {
        return a(v.pra, v.prb, v.ddra, v.ddrb, v.timer_a, v.timer_b,
                 v.latch_a, v.latch_b, v.cra, v.crb, v.icr_mask, v.icr_data,
                 v.tod, v.tod_latch, v.tod_alarm, v.tod_latched, v.tod_running, v.irq);
    };
    if (!cia(s.cia_a_) || !cia(s.cia_b_) ||
        !a(s.key_queue_, s.cia_a_sdr_, s.key_in_flight_)) return false;
    if (!a(s.pot_input_.latch, s.pot_input_.mouse_pullup)) return false;
    for (auto& port : s.pot_input_.ports) {
        if (!a(port.mouse, port.gamepad_pullup)) return false;
        for (auto& axis : port.axes)
            if (!a(axis.capacitor, axis.target, axis.counter, axis.phase,
                   axis.analog, axis.digital, axis.pressed)) return false;
    }
    auto& k = s.disk_;
    if (!a(k.image, k.track, k.track_index, k.cylinder, k.side, k.motor,
           k.selected, k.step_line, k.change_flag, k.direction_out,
           k.dma_active, k.words_remaining, k.position, k.length_written,
           k.last_length, k.reads, k.index_countdown, k.index_pulses,
           s.joy_dat_, s.joy_fire_, s.mouse_x_, s.mouse_y_,
           s.frame_.width, s.frame_.height, s.frame_.pixels)) return false;
    if (!a.sequence(s.log_, 19, [&a](auto& v) {
        return a(v.time, v.offset, v.value, v.vpos, v.hpos, v.from_copper);
    })) return false;
    if (s.config_.aga_bitplane_fetch && !a(s.config_.aga_palette)) return false;
    if (s.config_.aga_palette || s.config_.aga_bitplane_fetch) {
        if (!a(s.config_.cia_eclock_pipeline, s.config_.cia_paula_irq_delay)) return false;
    } else if (s.config_.cia_paula_irq_delay && !a(s.config_.cia_eclock_pipeline)) {
        return false;
    }
    if (s.config_.cia_paula_irq_delay &&
        (!a(s.cia_paula_pending_) ||
         (s.cia_paula_pending_ & ~(INTF_PORTS | INTF_EXTER)))) return false;
    if (s.config_.cia_eclock_pipeline) {
        for (auto* channel : {&s.cia_a_, &s.cia_b_}) {
            for (auto* timer : {&channel->pipeline_a, &channel->pipeline_b}) {
                if (!a(timer->input, timer->deferred) || timer->input > 3 ||
                    (timer->deferred & ~kCiaTimerDelayMask)) return false;
            }
            if (!a(channel->pending_timer_sources) || (channel->pending_timer_sources & ~3u))
                return false;
        }
    }
    if (s.config_.aga_palette) {
        if (!a(s.aga_colours_)) return false;
        for (u32 colour : s.aga_colours_)
            if (colour & ~(kAgaGenlock | kAgaRgb)) return false;
    }
    return !s.config_.aga_bitplane_fetch || a(s.aga_shift_high_);
}

void Chipset::swap_state(Chipset& other) noexcept {
    // References and on_frame_ belong to the destination host. Preserve them.
    auto fields = [](Chipset& s) {
        return std::tie(s.config_, s.regs_, s.hpos_, s.vpos_, s.lines_per_frame_, s.long_field_,
            s.colour_clocks_per_line_, s.now_, s.frames_, s.cia_divider_,
            s.pending_level_, s.cia_paula_pending_, s.copper_, s.display_, s.bpl_pointer_, s.shift_,
            s.shift_count_, s.aga_shift_high_, s.aga_shift_older_, s.last_index_, s.last_index_valid_,
            s.ham_previous_, s.aga_colours_,
            s.sprites_, s.blitter_, s.audio_, s.cia_a_, s.cia_b_, s.key_queue_,
            s.cia_a_sdr_, s.key_in_flight_, s.disk_, s.joy_dat_, s.joy_fire_,
            s.mouse_x_, s.mouse_y_, s.pot_input_, s.frame_, s.log_);
    };
    auto target = fields(*this);
    auto source = fields(other);
    target.swap(source);
}

bool Chipset::save_state(const std::string& path) const {
    materialize_audio_counters(now_);
    Writer a;
    const u32 version = config_.aga_bitplane_fetch ? kAgaFetchVersion :
                        config_.aga_palette ? kAgaPaletteVersion :
                        config_.cia_paula_irq_delay ? kCiaPaulaDelayVersion :
                        config_.cia_eclock_pipeline ? kEClockPipelineVersion : kImmediateCiaVersion;
    const bool extended = config_.interlaced_fields || config_.aga_bitplane_fetch;
    if (!a(kMagic)) return false;
    if (extended && !a(kRasterExtensionVersion, config_.interlaced_fields, long_field_)) return false;
    if (!a(version) || !transfer_state(*this, a)) return false;
    if (config_.aga_bitplane_fetch && !a(aga_shift_older_)) return false;
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(a.bytes.data()), static_cast<std::streamsize>(a.bytes.size()));
    f.close();
    return !f.fail();
}

bool Chipset::load_state(const std::string& path, ChipsetStateLoad mode) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto length = f.tellg();
    if (length < 8 || length > static_cast<std::streamoff>(kMaxStateBytes)) return false;
    std::vector<u8> bytes(static_cast<std::size_t>(length));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(bytes.data()), length)) return false;
    Reader a{bytes};
    u32 magic = 0, version = 0;
    if (!a(magic, version) || magic != kMagic) return false;
    const bool extended = version == kRasterExtensionVersion;
    bool interlaced = false, long_field = true;
    if (extended && !a(interlaced, long_field, version)) return false;
    if (version != 1 && version != kImmediateCiaVersion &&
        version != kEClockPipelineVersion && version != kCiaPaulaDelayVersion &&
        version != kAgaPaletteVersion && version != kAgaFetchVersion) return false;
    if (extended && ((!interlaced && !long_field) || (!interlaced && version != kAgaFetchVersion)))
        return false;
    if (version == 1 && (extended || mode != ChipsetStateLoad::AllowLegacyRegisters)) return false;

    // Parse off to the side. No MMIO writes, DMA or callbacks during parsing;
    // malformed/truncated snapshots cannot partially modify a running machine.
    materialize_audio_counters(now_);
    Chipset candidate(*this);
    candidate.config_.interlaced_fields = interlaced;
    candidate.long_field_ = long_field;
    candidate.config_.aga_bitplane_fetch = version == kAgaFetchVersion;
    candidate.aga_shift_older_.fill(0);
    if (!candidate.config_.aga_bitplane_fetch) candidate.aga_shift_high_.fill(0);
    candidate.config_.aga_palette = version == kAgaPaletteVersion;
    if (!candidate.config_.aga_palette) candidate.aga_colours_.fill(0);
    if (version != 1) {
        candidate.config_.cia_paula_irq_delay = version == kCiaPaulaDelayVersion;
        candidate.cia_paula_pending_ = 0;
        candidate.config_.cia_eclock_pipeline = version == kEClockPipelineVersion;
        if (!transfer_state(candidate, a)) return false;
        if (extended && candidate.config_.aga_bitplane_fetch && !a(candidate.aga_shift_older_))
            return false;
        if (!candidate.config_.cia_eclock_pipeline) {
            for (auto* cia : {&candidate.cia_a_, &candidate.cia_b_}) {
                cia->pipeline_a = {};
                cia->pipeline_b = {};
                cia->pending_timer_sources = 0;
            }
        }
        const auto& c = candidate;
        const u32 lines = c.config_.standard == VideoStandard::Pal ? kLinesPerFramePal : kLinesPerFrameNtsc;
        if (c.lines_per_frame_ != lines || c.colour_clocks_per_line_ != kColourClocksPerLinePal ||
            c.vpos_ >= lines || c.hpos_ >= c.colour_clocks_per_line_ || c.pending_level_ > 7 ||
            c.cia_divider_ >= kCiaTicksPerColourClock || c.display_.planes > 8 ||
            c.frame_.width > kMaxFramebufferWidth * 2 || c.frame_.height > 0x17f ||
            c.frame_.pixels.size() != static_cast<std::size_t>(c.frame_.width) * c.frame_.height) return false;
        if (c.pot_input_.latch & ~0xff00u) return false;
        for (const auto& port : c.pot_input_.ports)
            for (const auto& axis : port.axes)
                if (axis.capacitor > 511 || axis.target > 511 || axis.phase > 2) return false;
        for (const auto* cia : {&c.cia_a_, &c.cia_b_})
            if (cia->tod > 0xffffff || cia->tod_latch > 0xffffff || cia->tod_alarm > 0xffffff)
                return false;
    } else {
        // Historical v1 register/display import. It never contained the state
        // needed for full-machine continuation; retain that explicit scope.
        auto word32 = [&a](u16& value) {
            u32 v = 0;
            if (!a(v) || v > 0xffff) return false;
            value = static_cast<u16>(v);
            return true;
        };
        for (auto& v : candidate.regs_) if (!word32(v)) return false;
        auto& c = candidate.copper_;
        u32 waiting = 0;
        if (!a(c.pc, waiting) || waiting > 1 || !word32(c.wait_vpos) ||
            !word32(c.wait_hpos) || !word32(c.wait_mask_v) || !word32(c.wait_mask_h)) return false;
        c.waiting = waiting != 0;
        if (!a(candidate.bpl_pointer_)) return false;
        for (auto& s : candidate.sprites_) if (!a(s.pointer)) return false;
        if (!a(candidate.vpos_, candidate.hpos_) || candidate.vpos_ >= candidate.lines_per_frame_ ||
            candidate.hpos_ >= candidate.colour_clocks_per_line_) return false;
        c.enabled = (candidate.regs_[reg::DMACON >> 1] & (DMAF_MASTER | DMAF_COPPER)) ==
                    (DMAF_MASTER | DMAF_COPPER);
        candidate.recompute_display_window();
        candidate.update_interrupts();
    }
    if (a.pos != bytes.size()) return false;
    flush_audio_span(now_);
    swap_state(candidate);
    audio_span_begin_ = now_;
    audio_counters_until_ = audio_next_event_ = now_;
    update_shifter_bounds();
    schedule_bitplane_fetch(hpos_);
    schedule_copper_wait();
    chunky_indices_valid_ = false;
    sprite_row_dirty_ = true;
    return true;
}
} // namespace arecomp
