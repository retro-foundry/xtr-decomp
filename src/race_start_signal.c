#include "race_start_signal.h"

#include <string.h>

enum {
    CAR_BASE = 0x8e16da, CAR_STRIDE = 0xe2, HUMANS = 2, MODE = 4, LATCH = 6, BOOST_TIMER = 8, CUE = 0xb4,
    RACE_CARS = 0x8e1422, RACE_CONTROLS = 0x912c1e, GLOBAL_CUE = 0x9202b0, MAX_CARS = 8,
    COUNTDOWN = 0x90ecc4, COUNTDOWN_TICKS = 0x90ecc6,
    CURRENT_SIGNAL = 0x90d8c2, SIGNAL_ART = 0x90d8c4, SIGNALS = 5, SIGNAL_ROWS = 32, STRIP_BYTES = 16,
    VIEW_ROWS = 0x8e142c, LOCAL_VIEWS = 0x8e141c, STRIP_FIRST = 0x8e1494, STRIP_SECOND = 0x8e1490,
    DRAW_PALETTE = 0x91f570, DISPLAY_PALETTE_LIST = 0x8e1450, PALETTE_GAP = 0x84,
    SIGNAL_FIRST = 0x90ecc8, SIGNAL_SECOND = 0x90ece8, SAVED_PALETTE = 0x90ed08, SIGNAL_COLORS = 16,
};

static uint8_t *span(XtrEffectMemory memory, uint32_t address, uint32_t bytes)
{
    return memory.memory(memory.context, address, bytes);
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t longword(const uint8_t *p)
{
    return (uint32_t)word(p) << 16 | word(p + 2);
}

static void set_word(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static int32_t signed_word(uint16_t value)
{
    return value & 0x8000u ? (int32_t)value - 65536 : value;
}

bool xtr_sample_launch_grid(XtrEffectMemory memory, XtrLaunchGrid *grid)
{
    const uint16_t count = word(span(memory, RACE_CARS, 2));
    if (!count || count > MAX_CARS) return false;
    *grid = (XtrLaunchGrid){.car = CAR_BASE, .remaining = (uint16_t)(count - 1u),
                           .phase = word(span(memory, COUNTDOWN, 2)), .ticks = word(span(memory, COUNTDOWN_TICKS, 2))};
    do {
        uint8_t *car = span(memory, grid->car, BOOST_TIMER + 2);
        /* The original grid is ordered with human cars first. Stop
         * at the first AI car rather than scanning for a later human. */
        if (!word(car + HUMANS)) {
            grid->stopped_at_computer = true;
            return true;
        }
        grid->sampled_human = true;
        grid->controls = *span(memory, RACE_CONTROLS + grid->remaining, 1);
        XtrLaunchInput input = {word(car + MODE), word(car + LATCH), word(car + BOOST_TIMER)};
        grid->edge = xtr_launch_input(&input, (grid->controls & 1u) != 0,
                                      (int16_t)signed_word(grid->phase), (int16_t)signed_word(grid->ticks));
        grid->latch = input.latch;
        set_word(car + MODE, input.mode);
        set_word(car + LATCH, input.latch);
        set_word(car + BOOST_TIMER, input.timer);
        grid->car += CAR_STRIDE;
    } while (--grid->remaining != UINT16_MAX);
    return true;
}

uint32_t xtr_broadcast_start_cue(XtrEffectMemory memory, uint8_t cue)
{
    uint32_t driver = CAR_BASE;
    for (unsigned i = 0; i < MAX_CARS; ++i, driver += CAR_STRIDE)
        *span(memory, driver + CUE, 1) = cue;
    *span(memory, GLOBAL_CUE, 1) = cue;
    return driver;
}

bool xtr_draw_signal_strips(XtrEffectMemory memory, uint16_t signal, bool clear, XtrSignalStrips *strips)
{
    const unsigned views = word(span(memory, LOCAL_VIEWS, 2));
    if (!views || views > MAX_CARS || (!clear && signal >= SIGNALS)) return false;
    const uint16_t rows = word(span(memory, VIEW_ROWS, 2));
    const uint16_t offset = (uint16_t)((rows >> 2) * STRIP_BYTES);
    const uint16_t stride = (uint16_t)(rows * STRIP_BYTES);
    *strips = (XtrSignalStrips){
        .first = longword(span(memory, STRIP_FIRST, 4)) + (uint32_t)signed_word(offset),
        .second = longword(span(memory, STRIP_SECOND, 4)) + (uint32_t)signed_word(offset),
        .stride = stride, .offset = offset,
    };
    const uint8_t *art = NULL;
    if (!clear) {
        set_word(span(memory, CURRENT_SIGNAL, 2), signal);
        strips->art = SIGNAL_ART + 2u * SIGNAL_ROWS * STRIP_BYTES * signal;
        art = span(memory, strips->art, 2u * SIGNAL_ROWS * STRIP_BYTES);
        strips->last_pixels = longword(art + 2u * SIGNAL_ROWS * STRIP_BYTES - 4);
    }
    for (unsigned i = 0; i < views; ++i) {
        uint8_t *first = span(memory, strips->first, SIGNAL_ROWS * STRIP_BYTES);
        uint8_t *second = span(memory, strips->second, SIGNAL_ROWS * STRIP_BYTES);
        for (unsigned row = 0; row < SIGNAL_ROWS; ++row) {
            if (clear) {
                memset(first + row * STRIP_BYTES, 0, STRIP_BYTES);
                memset(second + row * STRIP_BYTES, 0, STRIP_BYTES);
            } else {
                memcpy(first + row * STRIP_BYTES, art + 2u * row * STRIP_BYTES, STRIP_BYTES);
                memcpy(second + row * STRIP_BYTES, art + (2u * row + 1u) * STRIP_BYTES, STRIP_BYTES);
            }
        }
        strips->first += stride;
        strips->second += stride;
    }
    return true;
}

XtrSignalPalette xtr_swap_signal_palette(XtrEffectMemory memory, bool restore)
{
    const uint32_t display = longword(span(memory, DISPLAY_PALETTE_LIST, 4)) + 10u;
    XtrSignalPalette palette = {DRAW_PALETTE, DRAW_PALETTE + PALETTE_GAP, display, display + PALETTE_GAP,
                                SAVED_PALETTE, 0};
    for (unsigned i = 0; i < SIGNAL_COLORS; ++i) {
        uint8_t *first = span(memory, palette.first, 2), *second = span(memory, palette.second, 2);
        uint8_t *saved = span(memory, palette.saved, 4);
        uint16_t color1, color2;
        if (restore) {
            color1 = word(saved);
            color2 = word(saved + 2);
        } else {
            set_word(saved, word(first));
            set_word(saved + 2, word(second));
            color1 = word(span(memory, SIGNAL_FIRST + 2u * i, 2));
            color2 = word(span(memory, SIGNAL_SECOND + 2u * i, 2));
        }
        set_word(first, color1);
        set_word(second, color2);
        set_word(span(memory, palette.display_first, 2), color1);
        set_word(span(memory, palette.display_second, 2), color2);
        palette.last_color = color2;
        palette.first += 4;
        palette.second += 4;
        palette.display_first += 4;
        palette.display_second += 4;
        palette.saved += 4;
    }
    return palette;
}
