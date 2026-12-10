#include "race_startup.h"
#include "race_car_tick.h"
#include "race_export.h"
#include "race_palette.h"
#include "race_ram.h"
#include "race_setup.h"

enum {
    CARS = 0x8e16da, CAR_BYTES = 0xe2, CAR_COUNT = 8,
    TUNING = 0x8e157a, TUNING_BYTES = 0x2c,
    GRID_ORDER = 0x8e1eda, COURSE = 0x8e1fa2, DUST = 0x902372, DUST_BYTES = 0x1e8,
};

static void copy_words(XtrEffectMemory m, uint32_t from, uint32_t to, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        xtr_ram_write16(m, to + 2 * i, xtr_ram_read16(m, from + 2 * i));
}

static void bind_controls(XtrEffectMemory m, uint32_t source, const uint8_t *controls)
{
    enum { DEVICES = 0x912c34, BUTTONS = 0x912ce4, KEYBOARD = 0x912e14 };
    static const uint32_t axis_fields[] = {4, 8, 0x10, 0x20};
    static const uint32_t diagonal_fields[] = {0x14, 0x18, 0x24, 0x28};
    uint32_t initial = xtr_ram_read32(m, 0x912c2a);
    for (unsigned slot = 0; slot < XTR_START_CONTROLLERS; ++slot) {
        const unsigned offset = slot * XTR_START_CONTROL_BYTES;
        const uint8_t *raw = controls ? controls + offset : m.memory(m.context, source + offset, XTR_START_CONTROL_BYTES);
        const XtrStartControls binding = xtr_start_controls(raw, slot);
        initial |= binding.initial_mask;
        if (binding.keyboard) {
            for (unsigned key = 0; key < 5; ++key)
                xtr_ram_write32(m, KEYBOARD + 4u * raw[4 + key], binding.key_masks[key]);
        } else {
            const unsigned socket = binding.socket;
            xtr_ram_write16(m, 0x912c2e + 2 * (socket < 2 ? socket : 2), binding.selector);
            for (unsigned axis = 0; axis < 4; ++axis)
                xtr_ram_write32(m, DEVICES + 0x2c * socket + axis_fields[axis], binding.axes[axis]);
            for (unsigned button = 0; button < 6; ++button)
                xtr_ram_write32(m, BUTTONS + 0x18 * socket + 4 * button, binding.buttons[button]);
        }
    }
    xtr_ram_write32(m, 0x912c2a, initial);
    for (unsigned socket = 0; socket < XTR_START_CONTROLLERS; ++socket) {
        const uint32_t base = DEVICES + 0x2c * socket;
        uint32_t axes[4], diagonals[4];
        for (unsigned axis = 0; axis < 4; ++axis)
            axes[axis] = xtr_ram_read32(m, base + axis_fields[axis]);
        xtr_start_control_diagonals(axes, diagonals);
        for (unsigned axis = 0; axis < 4; ++axis)
            xtr_ram_write32(m, base + diagonal_fields[axis], diagonals[axis]);
    }
}

static XtrEffectFault import_tuning(XtrEffectMemory m, uint32_t settings, XtrRaceMode mode)
{
    const uint32_t drivers = xtr_ram_read32(m, settings + 0x50);
    const uint32_t tuning = xtr_ram_read32(m, settings + 0x54);
    for (unsigned i = 0; i < CAR_COUNT; ++i) {
        const uint32_t car = CARS + i * CAR_BYTES, driver = drivers + i * 0x22;
        const uint16_t slot = xtr_ram_read16(m, driver + 2);
        if (slot >= CAR_COUNT) return (XtrEffectFault){"invalid XTR race tuning slot", slot};
        xtr_ram_write16(m, car + 0x30, slot);
        if (mode.mode == 0 && xtr_ram_read8(m, driver + 0x18)) {
            xtr_ram_write16(m, car + 0x20, 6);
            xtr_ram_write16(m, car + 0x2c, 6);
        }
        xtr_ram_write8(m, driver + 0x18, 0);
        const uint32_t dest = TUNING + TUNING_BYTES * (uint32_t)slot + 0x18;
        const uint32_t source = tuning + TUNING_BYTES * (uint32_t)slot + 0x18;
        copy_words(m, source, dest, 5);
        if (xtr_ram_read16(m, driver)) {
            if ((mode.mode || xtr_ram_read16(m, 0x8e1542)) && !xtr_ram_read16(m, 0x8e140e))
                xtr_ram_write16(m, dest, xtr_ram_read16(m, 0x901bc4u + 2u * slot));
            copy_words(m, source + 10, dest + 10, 4);
        }
        xtr_ram_write16(m, driver + 4, 1);
    }
    return (XtrEffectFault){0};
}

static void override_tuning(XtrEffectMemory m, unsigned first, unsigned count, uint32_t controls)
{
    for (unsigned i = 0; i < count; ++i) {
        if (!xtr_ram_read8(m, controls + i * XTR_START_CONTROL_BYTES + 3)) continue;
        const uint32_t car = CARS + (first + i) * CAR_BYTES;
        const uint16_t slot = xtr_ram_read16(m, car + 0x30);
        xtr_ram_write16(m, car + 0x4a, 1);
        /* import_tuning has checked the slot in every car record. */
        copy_words(m, 0x8e154e + 0x18, TUNING + TUNING_BYTES * (uint32_t)slot + 0x18, 9);
    }
}

static uint16_t signed_byte_word(uint8_t value)
{
    return (uint16_t)((value & 0x80u) ? 0xff00u | value : value);
}

/* $918c9a: import one FrontEnd settings record. A0 stays live for the
 * renderer preference check in the course binding. */
XtrEffectFault xtr_race_import_settings(XtrCallbackState *f, XtrEffectMemory m, const uint8_t *local_controls)
{
    const uint32_t settings = xtr_ram_read32(m, 0x8e1f60);
    const XtrRaceMode mode = xtr_race_mode(xtr_ram_read16(m, settings));
    xtr_ram_write16(m, 0x8e1540, (uint16_t)mode.mode);
    if (mode.special) xtr_ram_write16(m, 0x8e1542, 1);
    xtr_ram_write16(m, 0x8e1412, (uint16_t)(xtr_ram_read16(m, settings + 2) - 1u));
    if (mode.mode == 0) xtr_ram_write16(m, 0x8e1522, xtr_ram_read16(m, settings + 4));
    if (mode.mode < 0) xtr_ram_write16(m, 0x90fa18, xtr_ram_read16(m, settings + 6));
    xtr_ram_write8(m, 0x90d72f, xtr_ram_read8(m, settings + 8));
    xtr_ram_write16(m, 0x90d72e, (uint16_t)(1u - xtr_ram_read16(m, 0x90d72e)));
    xtr_ram_write8(m, 0x8e140f, xtr_ram_read8(m, settings + 9));
    const unsigned home = xtr_ram_read16(m, settings + 0xa), visitors = xtr_ram_read16(m, settings + 0xc);
    xtr_ram_write16(m, 0x8e1418, (uint16_t)home);
    xtr_ram_write16(m, 0x8e141a, (uint16_t)visitors);
    xtr_ram_write16(m, 0x8e1420, xtr_ram_read16(m, settings + 0xe));
    xtr_ram_write8(m, 0x920300, xtr_ram_read8(m, settings + 0x10));
    xtr_ram_write8(m, 0x90fa1f, xtr_ram_read8(m, settings + 0x11));
    const uint32_t demo = xtr_ram_read32(m, settings + 0x14);
    xtr_ram_write16(m, 0x8e1410, demo != 0);
    xtr_ram_write32(m, 0x90fa1a, demo);
    xtr_ram_write32(m, COURSE, xtr_ram_read32(m, settings + 0x38));
    xtr_ram_write16(m, 0x8e1520, xtr_ram_read16(m, settings + 0x3c));
    const uint32_t controls = xtr_ram_read32(m, settings + 0x3e);
    if (xtr_ram_read8(m, settings + 0x42))
        copy_words(m, xtr_ram_read32(m, settings + 0x44), XTR_RACE_SCREEN_PROFILES, XTR_RACE_SCREEN_PROFILE_BYTES / 2);
    xtr_ram_write8(m, 0x8e1417, xtr_ram_read8(m, settings + 0x48));
    const uint16_t link = (xtr_ram_read8(m, settings + 0x4a) & 0x80u)
                        ? (uint16_t)(xtr_ram_read8(m, settings + 0x49) + 1u) : 0;
    xtr_ram_write16(m, 0x8e1414, link);
    xtr_ram_write16(m, 0x90cee2, xtr_ram_read16(m, settings + 0x4c));
    xtr_ram_write16(m, 0x90cee4, xtr_ram_read16(m, settings + 0x4e));
    copy_words(m, xtr_ram_read32(m, settings + 0x58), GRID_ORDER, CAR_COUNT);
    const uint32_t seed = xtr_ram_read32(m, settings + 0x5c);
    xtr_ram_write32(m, 0x91cd88, seed);
    xtr_ram_write32(m, 0x91cd8c, seed);
    const XtrEffectFault fault = import_tuning(m, settings, mode);
    if (fault.reason) return fault;
    xtr_ram_write16(m, 0x90fb20, signed_byte_word(xtr_ram_read8(m, settings + 0x66)));
    xtr_ram_write16(m, 0x90fb22, signed_byte_word(xtr_ram_read8(m, settings + 0x69)));
    bind_controls(m, controls, local_controls);
    if (home + visitors > CAR_COUNT) return (XtrEffectFault){"invalid XTR human roster", 0x8e1418};
    const bool visiting_view = xtr_ram_read16(m, 0x8e1416) != 0;
    override_tuning(m, visiting_view ? home : 0, visiting_view ? visitors : home, controls);
    if (link)
        override_tuning(m, visiting_view ? 0 : home, visiting_view ? home : visitors,
                        xtr_ram_read32(m, settings + 0x6e));
    xtr_ram_write16(m, settings + 0x60, 2);
    xtr_ram_write16(m, 0x8e14d2, 0);
    f->a[0] = settings;
    xtr_callback_test(f, 16, 0);
    return (XtrEffectFault){0};
}

/* $91968e: split RGB into the paired high and low words of each bank.
 * These are consumed as palette data, not written to a display device. */
static void bind_course_palette(XtrCallbackState *f, XtrEffectMemory m, uint32_t track)
{
    enum { SPRITE_BANK = 0x91f570, COURSE_BANK = 0x91ef3c, STRIDE = 0x108 };
    const uint32_t colours = xtr_ram_read32(m, track + 0x78);
    xtr_ram_write32(m, colours, 0);
    XtrPaletteWords words = {0};
    for (unsigned bank = 0; bank < 8; ++bank) {
        const uint32_t table = bank < 2 ? SPRITE_BANK + bank * STRIDE : COURSE_BANK + (bank - 2) * STRIDE;
        for (unsigned i = 0; i < XTR_COURSE_PALETTE_SIZE; ++i) {
            words = xtr_split_course_rgb(xtr_ram_read32(m, colours + 4 * (bank * XTR_COURSE_PALETTE_SIZE + i)));
            xtr_ram_write16(m, table + 4 * i, words.high);
            xtr_ram_write16(m, table + 0x84 + 4 * i, words.low);
        }
    }
    f->a[0] = colours + 1024;
    f->a[1] = COURSE_BANK + 6 * STRIDE;
    f->a[2] = f->a[1] - 4;
    f->d[0] = words.high & 0xf00u;
    f->d[1] = words.low & 0xf00u;
    f->d[2] = words.low;
    xtr_callback_word(&f->d[6], 0xffff);
    xtr_callback_word(&f->d[7], 0xffff);
    f->x = 0;
    xtr_callback_test(f, 16, words.low);
}

/* $919334: bind the decoded course descriptor and start the grid. */
XtrEffectFault xtr_race_bind_course(XtrCallbackState *f, XtrEffectMemory m)
{
    const XtrRaceStartRules rules = xtr_race_start_rules((XtrRaceStartInputs){
        .home = xtr_ram_read16(m, 0x8e1418), .visitors = xtr_ram_read16(m, 0x8e141a),
        .computer = xtr_ram_read16(m, 0x8e1420),
        .first_power_limit = xtr_ram_read16(m, 0x8e1404), .second_power_limit = xtr_ram_read16(m, 0x8e1406),
        .race_mode = (int16_t)xtr_ram_read16(m, 0x8e1540), .engine = (int16_t)xtr_ram_read16(m, 0x8e1412),
        .special_mode = xtr_ram_read16(m, 0x8e1542) != 0, .visiting_view = xtr_ram_read16(m, 0x8e1416) != 0,
        .wants_demo = xtr_ram_read16(m, 0x8e1410) != 0, .allow_race_items = xtr_ram_read16(m, 0x90d72e) == 0,
    });
    if (!rules.total || rules.total > CAR_COUNT)
        return (XtrEffectFault){"invalid XTR starting field size", XTR_RACE_BIND_COURSE};
    static const uint32_t clocks[] = {0x8e14b6, 0x8e14c2, 0x8e14c6, 0x8e14be};
    for (unsigned i = 0; i < sizeof clocks / sizeof *clocks; ++i)
        xtr_ram_write32(m, clocks[i], 0);
    xtr_ram_write16(m, 0x8e141c, rules.local);
    xtr_ram_write16(m, 0x8e1422, rules.total);
    if (!rules.demo) xtr_ram_write16(m, 0x8e1410, 0);
    xtr_ram_write16(m, 0x8e1404, rules.first_power_limit);
    xtr_ram_write16(m, 0x8e1406, rules.second_power_limit);
    xtr_ram_write16(m, 0x90d730, rules.items_locked);
    static const struct { uint32_t address; uint16_t value; } words[] = {
        {0x912c14, 0xffff}, {0x912c16, 1}, {0x903b1a, 0xffff}, {0x8e1506, 0},
        {0x8e151c, 2}, {0x8e151e, 1}, {0x90ecc4, 5}, {0x90ecc6, 100},
        {0x8e1536, 0}, {0x8e1538, 0}, {0x8e153a, 1}, {0x8e153c, 0},
        {0x8e1464, 0}, {0x8e144e, 0},
    };
    for (unsigned i = 0; i < sizeof words / sizeof *words; ++i)
        xtr_ram_write16(m, words[i].address, words[i].value);
    xtr_ram_write16(m, 0x8e153e, xtr_ram_read16(m, 0x8e1414) >= 2
                    ? (uint16_t)(xtr_ram_read16(m, 0x90cee4) - 1u) : 0);
    xtr_ram_write32(m, 0x8dfa80, xtr_ram_read16(m, f->a[0] + 0x36) & 0x30u ? 0x8dfad4 : 0x8dfa84);

    const uint32_t track = xtr_ram_read32(m, COURSE);
    static const struct { uint32_t source, destination; } pointers[] = {
        {0x5c, 0x8e1fa6}, {0x64, 0x8e1fae}, {0x60, 0x8e1faa}, {0xb6, 0x8e1fb2},
        {0xa6, 0x8e1fb6}, {0xaa, 0x8e1fba}, {0xae, 0x8e1fbe}, {0xb2, 0x8e1fc2},
        {0x146, 0x8e1fd4}, {0x112, 0x8e1fca}, {0x14e, 0x8e140a}, {0x74, 0x8e1fc6},
        {0x7c, 0x900f2c}, {0x80, 0x900f30}, {0xc2, 0x902352}, {0xc6, 0x90234a},
    };
    for (unsigned i = 0; i < sizeof pointers / sizeof *pointers; ++i)
        xtr_ram_write32(m, pointers[i].destination, xtr_ram_read32(m, track + pointers[i].source));
    xtr_ram_write16(m, 0x8e1f9e, xtr_ram_read16(m, track + 0xba));
    xtr_ram_write16(m, 0x8e1fa0, xtr_ram_read16(m, track + 0xbc));
    xtr_ram_write16(m, 0x8e1fd8, xtr_ram_read16(m, track + 0x144));
    const uint16_t surface = xtr_ram_read16(m, track + 0x140);
    xtr_ram_write16(m, 0x8e1fce, surface);
    xtr_ram_write32(m, 0x90ced6, xtr_ram_read32(m, 0x90ce8eu + 4 * xtr_ram_word_index(surface)));
    const uint16_t surface_limit = xtr_ram_read16(m, track + 0x142);
    xtr_ram_write16(m, 0x8e1fd0, surface_limit);
    xtr_ram_write16(m, 0x8e1fd2, xtr_course_surface_limit(surface_limit));
    xtr_ram_write16(m, 0x8e1fda, 0);
    xtr_ram_write16(m, 0x9047e8, (uint16_t)(xtr_ram_read16(m, track + 0xbe) - 1u));
    xtr_ram_write16(m, 0x902348, (uint16_t)(xtr_ram_read16(m, track + 0xc0) - 1u));
    xtr_ram_write32(m, 0x90234e, track + 0xfa);
    static const uint32_t empty_counters[] = {0x9047e4, 0x903558, 0x9047e6, 0x904482};
    for (unsigned i = 0; i < sizeof empty_counters / sizeof *empty_counters; ++i)
        xtr_ram_write16(m, empty_counters[i], 0xffff);
    for (unsigned i = 0; i < CAR_COUNT; ++i) {
        xtr_ram_write16(m, DUST + i * DUST_BYTES, 0xffff);
        xtr_ram_write32(m, 0x8e1efa + 4 * i, ((i + 1u) << 16) | (0xffffu - i));
    }
    for (unsigned i = 0; i < rules.total; ++i)
        xtr_ram_write16(m, 0x8e1efa + 4 * i, (uint16_t)(xtr_ram_read16(m, GRID_ORDER + 2 * i) + 1u));
    f->a[4] = CARS;
    f->a[5] = track;
    bind_course_palette(f, m, track);
    f->pc = XTR_RACE_PLACE_GRID;
    return (XtrEffectFault){0};
}

static XtrStartPose authored_pose(XtrEffectMemory m, uint32_t track, unsigned slot)
{
    return (XtrStartPose){xtr_ram_read32(m, track + 4 + 4 * slot), xtr_ram_read32(m, track + 0x24 + 4 * slot),
                          xtr_ram_read16(m, track + 0x44 + 2 * slot)};
}

static void write_pose(XtrEffectMemory m, uint32_t car, XtrGridPlacement pose)
{
    xtr_ram_write32(m, car + 0x6c, pose.position.x);
    xtr_ram_write32(m, car + 0x70, pose.position.z);
    xtr_ram_write16(m, car + 0x5a, pose.position.heading);
    xtr_ram_write16(m, car + 0x8a, pose.position.heading);
    xtr_ram_write32(m, car + 0x56, pose.fixed_heading);
    xtr_ram_write32(m, car + 0x5c, pose.fixed_heading);
    xtr_ram_write32(m, car + 0x8e, pose.camera_x);
    xtr_ram_write32(m, car + 0x92, pose.camera_z);
    xtr_ram_write16(m, car + 0x96, pose.camera_cell_x);
    xtr_ram_write16(m, car + 0x98, pose.camera_cell_z);
}

typedef struct { uint32_t gear, traction; } StartLimits;

static StartLimits car_limits(XtrEffectMemory m)
{
    return (StartLimits){xtr_ram_read32(m, 0x901bd4), xtr_ram_read32(m, 0x901be4)};
}

static void apply_limits(XtrEffectMemory m, uint32_t car, StartLimits limits)
{
    xtr_ram_write16(m, car + 0x46,
                    xtr_ram_read16(m, limits.gear + 2 * xtr_ram_word_index(xtr_ram_read16(m, car + 0x44))));
    xtr_ram_write16(m, car + 0x48,
                    xtr_ram_read16(m, limits.traction + 2 * xtr_ram_word_index(xtr_ram_read16(m, car + 0x42))));
}

/* $91974c: lay out the grid in the menu's order. Arena poses replace
 * the grid positions and camera yaw after the common per-car reset. */
XtrEffectFault xtr_race_place_grid(XtrCallbackState *f, XtrEffectMemory m)
{
    const unsigned count = xtr_ram_read16(m, 0x8e1422);
    if (!count || count > CAR_COUNT) return (XtrEffectFault){"invalid XTR starting field size", XTR_RACE_PLACE_GRID};
    const uint32_t track = xtr_ram_read32(m, COURSE), route = xtr_ram_read32(m, 0x8e1fc2);
    XtrStartGrid grid = xtr_start_grid(authored_pose(m, track, 0));
    const StartLimits limits = car_limits(m);
    static const struct { uint32_t offset; uint16_t value; } seeds[] = {
        {0x00, 0xb68e}, {0x04, 0}, {0x1a, 0}, {0x1c, 0}, {0x34, 0},
        {0x52, 0}, {0x54, 0}, {0x64, 0}, {0x6a, 0}, {0x78, 0}, {0x86, 0x55},
        {0x88, 0x298}, {0x9a, 0xfff6}, {0x9c, 0xfff6}, {0xa0, 0},
        {0xb0, 0}, {0xb2, 0}, {0xbe, 0}, {0xc8, 0x18}, {0xca, 0xffff}, {0xcc, 0x2ee},
    };
    for (unsigned i = 0; i < count; ++i) {
        const unsigned slot = xtr_ram_read16(m, GRID_ORDER + 2 * i);
        if (slot >= CAR_COUNT) return (XtrEffectFault){"invalid XTR starting grid slot", GRID_ORDER + 2 * i};
        const uint32_t car = CARS + CAR_BYTES * slot;
        const XtrGridPlacement placement = xtr_next_grid_place(&grid);
        write_pose(m, car, placement);
        xtr_ram_write16(m, car + 0x74, placement.cell_x);
        xtr_ram_write16(m, car + 0x76, placement.cell_z);
        xtr_ram_write16(m, car + 0xaa, count == 1 ? 0 : (uint16_t)(i + 1));
        xtr_ram_write16(m, car + 0xa2, count == 1 ? 12 : 0);
        xtr_ram_write32(m, car + 0x82, car);
        xtr_ram_write32(m, car + 0x3c, 0);
        for (unsigned k = 0; k < sizeof seeds / sizeof *seeds; ++k)
            xtr_ram_write16(m, car + seeds[k].offset, seeds[k].value);
        apply_limits(m, car, limits);
        xtr_ram_write16(m, car + 0xae, (uint16_t)(xtr_ram_read16(m, 0x8e1f9e) - 1u));
        const uint32_t profile = TUNING + TUNING_BYTES * (uint32_t)xtr_ram_read16(m, car + 0x30);
        const uint32_t model = xtr_ram_read32(m, profile + 0x14);
        xtr_ram_write16(m, car + 0x7c, xtr_ram_read16(m, model));
        xtr_ram_write16(m, car + 0x7e, xtr_ram_read16(m, model + 0x30));
        xtr_ram_write16(m, car + 0x80, xtr_ram_read16(m, model + 2));
        const uint16_t lookahead = xtr_ram_read16(m, car + 0xc6);
        xtr_ram_write16(m, car + 0xc4, lookahead);
        xtr_ram_write16(m, car + 0xc0, xtr_start_route_target(
            xtr_ram_read16(m, route), xtr_ram_read16(m, route + 4), lookahead));
        xtr_ram_write16(m, car + 0xc2, xtr_start_route_target(
            xtr_ram_read16(m, route + 2), xtr_ram_read16(m, route + 6), lookahead));
        xtr_ram_write8(m, car + 0xb4, 1);
    }
    if (count == 1) {
        xtr_ram_write16(m, 0x8e1522, 2);
        xtr_ram_write16(m, 0x90d72e, 1);
    }
    if (xtr_ram_read16(m, 0x8e1540) & 0x8000u)
        for (unsigned i = 0; i < count; ++i)
            write_pose(m, CARS + CAR_BYTES * i, xtr_start_pose(authored_pose(m, track, i)));
    if (!xtr_car_open_extra_view(f, m)) return (XtrEffectFault){"invalid XTR opening camera", XTR_CAR_VIEW_SETUP};
    return (XtrEffectFault){0};
}

static void prepare_course_objects(XtrEffectMemory m, int16_t mode)
{
    const uint32_t objects = xtr_ram_read32(m, 0x902352);
    const int16_t last = (int16_t)xtr_ram_read16(m, 0x9047e8);
    const bool special = xtr_ram_read16(m, 0x8e1542) != 0;
    int16_t active_last = last;
    for (int32_t i = 0; i <= last; ++i) {
        const uint32_t object = objects + 16u * (uint32_t)i;
        const int16_t kind = (int16_t)xtr_ram_read16(m, object + 0xc);
        switch (xtr_start_object(kind, mode, special)) {
        case XTR_START_OBJECT_DISABLE:
            xtr_ram_write16(m, object + 2, 0);
            --active_last;
            break;
        case XTR_START_OBJECT_VARIANT_1:
        case XTR_START_OBJECT_VARIANT_2:
            xtr_ram_write16(m, object + 0xe, 0);
            xtr_ram_write32(m, object + 8, kind > 100 ? 0x90537a : 0x905356);
            break;
        case XTR_START_OBJECT_KEEP: break;
        }
    }
    xtr_ram_write16(m, 0x9047e8, (uint16_t)active_last);
}

/* $919ace and $919e9e: assign drivers, tune every record, and prepare
 * the pickups and dust allocations before status artwork is staged. */
XtrEffectFault xtr_race_build_roster(XtrCallbackState *f, XtrEffectMemory m)
{
    const int16_t mode = (int16_t)xtr_ram_read16(m, 0x8e1540);
    const XtrStartingRoster roster = {
        xtr_ram_read16(m, 0x8e1418), xtr_ram_read16(m, 0x8e141a), xtr_ram_read16(m, 0x8e141c),
        xtr_ram_read16(m, 0x8e1416) != 0, xtr_ram_read16(m, 0x8e1414) != 0,
        mode < 0, xtr_ram_read16(m, 0x8e140e) != 0,
    };
    const unsigned humans = roster.home + roster.visitors;
    const unsigned total = humans + xtr_ram_read16(m, 0x8e1420);
    if (total > CAR_COUNT || roster.local > 4)
        return (XtrEffectFault){"invalid XTR roster for Race initialization", XTR_RACE_BUILD_ROSTER};
    if (total > humans) {
        /* A0 still names the previous camera setup's source car, not the
         * computer car being initialized. The muls index narrows to a word. */
        const uint16_t source = xtr_ram_read16(m, f->a[0] + 0x30);
        const uint32_t tune = TUNING + xtr_ram_word_index((uint16_t)(source * TUNING_BYTES));
        const uint16_t seed = xtr_ram_read16(m, tune + 0x2a);
        for (unsigned i = humans; i < total; ++i)
            xtr_ram_write16(m, CARS + i * CAR_BYTES + 0xce, seed);
    }
    for (unsigned i = 0; i < total; ++i) {
        const uint32_t car = CARS + i * CAR_BYTES;
        const XtrStartingSeat seat = xtr_starting_seat(roster, i);
        xtr_ram_write16(m, car + 2, (uint16_t)seat.controller);
        if (seat.local_view) xtr_ram_write16(m, car + 0x1a, 1);
        const uint32_t profile = seat.profile == XTR_CAR_PROFILE_ARENA ? 0x90d75a : 0x90d782u +
            (seat.profile == XTR_CAR_PROFILE_SHARED ? 0 : xtr_ram_word_index((uint16_t)(xtr_ram_read16(m, car + 0x30) * 0x28u)));
        xtr_ram_write32(m, car + 0xba, profile);
    }

    const StartLimits limits = car_limits(m);
    const bool replace_models = xtr_ram_read16(m, 0x90fb20) != 0;
    static const struct { uint32_t source, destination; } tuning_words[] = {
        {0x18, 0x40}, {0x1e, 0x42}, {0x20, 0x44}, {0x22, 0x4c},
        {0x24, 0x4e}, {0x26, 0x50}, {0x28, 0xc6},
    };
    for (unsigned i = 0; i < CAR_COUNT; ++i) {
        const uint32_t car = CARS + i * CAR_BYTES;
        const uint16_t id = xtr_ram_read16(m, car + 0x30);
        if (id >= CAR_COUNT) return (XtrEffectFault){"invalid XTR race tuning slot", id};
        const uint32_t profile = TUNING + TUNING_BYTES * (uint32_t)id;
        xtr_ram_write32(m, car + 0xa6, 0);
        xtr_ram_write32(m, car + 0x38, xtr_ram_read32(m, profile + 0x1a));
        for (unsigned k = 0; k < sizeof tuning_words / sizeof *tuning_words; ++k)
            xtr_ram_write16(m, car + tuning_words[k].destination, xtr_ram_read16(m, profile + tuning_words[k].source));
        apply_limits(m, car, limits);
        if (replace_models && xtr_ram_read16(m, car + 2)) {
            xtr_ram_write32(m, profile + 0x14, 0x905602);
            const uint32_t model = xtr_ram_read32(m, 0x8e1546);
            copy_words(m, model + 0x80, model + 0x10u * id, 8);
        }
    }
    for (unsigned i = roster.local; i < 4; ++i) {
        const uint32_t inactive = 0x90fa08u - 8 * (i - roster.local + 1);
        xtr_ram_write32(m, inactive, UINT32_MAX);
        xtr_ram_write32(m, inactive + 4, UINT32_MAX);
    }
    prepare_course_objects(m, mode);
    for (unsigned offset = 0; offset < CAR_COUNT * DUST_BYTES; offset += 4)
        xtr_ram_write32(m, DUST + offset, UINT32_MAX);
    const int16_t dust = (int16_t)xtr_ram_read16(m, 0x8dfa70);
    for (unsigned i = 0; i < CAR_COUNT; ++i) {
        const int slot = xtr_start_dust_slot(dust, roster, i);
        xtr_ram_write32(m, CARS + i * CAR_BYTES + 0x16, slot < 0 ? 0 : DUST + (uint32_t)slot * DUST_BYTES);
    }
    return (XtrEffectFault){0};
}
