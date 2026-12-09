#include "race_vehicle_contact.h"
#include "race_ram.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    BASE = 0x8e0000, SELF = 0x8e16da, PEER = SELF + 0xe2, WALL = 0x8e2500,
    STACK = 0x8e3001, VECTORS = 0x8e2d7c,
};
static const uint32_t internal_return = UINT32_C(0xfffffff0);
static uint8_t ram[0x50000];
static XtrCallbackState frame;
static XtrVehicleContactStats trace;
static unsigned calls;

static uint8_t *span(void *context, uint32_t address, uint32_t bytes)
{
    (void)context;
    const uint32_t offset = address - BASE;
    if (offset >= sizeof ram || bytes > sizeof ram - offset) abort();
    return ram + offset;
}

static void call(void *, uint32_t);
static const XtrVehicleContact vehicle = {
    .memory = {.memory = span, .vectors = VECTORS}, .frame = &frame, .call = call, .trace = &trace,
};

static void expect(bool result, const char *name)
{
    if (!result) {
        fprintf(stderr, "Vehicle contact case %s differs\n", name);
        exit(EXIT_FAILURE);
    }
}

static void call(void *context, uint32_t entry)
{
    (void)context;
    const uint32_t prior = frame.pc;
    expect(entry == XTR_VEHICLE_QUIET, "wall reset callback");
    frame.a[7] -= 4;
    xtr_ram_write32(vehicle.memory, frame.a[7], internal_return);
    frame.pc = entry;
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == internal_return, "wall reset returns to caller");
    frame.pc = prior;
    ++calls;
}

int main(void)
{
    const XtrEffectMemory m = vehicle.memory;
    frame.a[4] = SELF;
    frame.a[7] = STACK;
    frame.pc = XTR_VEHICLE_CONTACT;
    xtr_ram_write16(m, SELF + 0xcc, 2);
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == XTR_VEHICLE_SWEEP && frame.a[6] == 0 && frame.a[7] == STACK - 4 &&
           xtr_ram_read16(m, SELF + 0xcc) == 2 && xtr_ram_read32(m, STACK - 4) == XTR_VEHICLE_ACCEPT,
           "packed wall continuation");

    frame.pc = XTR_WALL_HIT;
    frame.a[5] = WALL;
    frame.a[7] -= 8;
    frame.a[6] = UINT32_C(0xfffffffe);
    xtr_ram_write16(m, SELF + 0x64, 1024);
    xtr_vehicle_contact_step(&vehicle);
    expect(calls == 1 && trace.wall_stops == 1 && frame.pc == XTR_VEHICLE_RESTORE &&
           frame.a[7] == STACK - 4 && xtr_ram_read16(m, SELF + 4) == 19,
           "second wall contact discards its coordinates and sets quiet mode");
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == XTR_VEHICLE_ACCEPT && frame.a[7] == STACK && xtr_ram_read16(m, SELF + 0x64) == 0,
           "wall stop restores position and consumes the packed return");

    frame.a[1] = PEER;
    frame.pc = XTR_PEER_RISING;
    frame.d[2] = 0x12340000;
    xtr_ram_write16(m, SELF + 8, 5);
    xtr_ram_write16(m, PEER + 8, 9);
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == XTR_VEHICLE_RESTORE && xtr_ram_read16(m, SELF + 8) == 0xfffb &&
           xtr_ram_read16(m, PEER + 8) == 14 && trace.air_bounces == 1 && frame.d[2] == 0x12340005 &&
           xtr_callback_flags(&frame) == XTR_FLAG_EXTEND, "lower car bounces and transfers vertical speed");

    frame.pc = XTR_PEER_FALLING;
    xtr_ram_write16(m, SELF + 0x2c, 0xfffb);
    xtr_ram_write16(m, SELF + 4, 12);
    xtr_ram_write16(m, SELF + 8, 6);
    xtr_ram_write16(m, PEER + 8, 0xfff8);
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == XTR_VEHICLE_RESTORE && xtr_ram_read16(m, SELF + 8) == 0xfffe &&
           xtr_ram_read16(m, PEER + 8) == 8 && trace.air_reflections == 1 &&
           xtr_ram_read8(m, SELF + 0xb4) == 3, "shielded lower car reflects a descending peer");

    frame.pc = XTR_PEER_FALLING;
    xtr_ram_write16(m, SELF + 0x2c, 0);
    xtr_ram_write16(m, SELF + 0x64, 1024);
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == 0x913e20 && xtr_ram_read16(m, SELF + 4) == 20 && xtr_ram_read16(m, SELF + 8) == 2 &&
           xtr_ram_read16(m, SELF + 0x64) == 0 && xtr_ram_read8(m, SELF + 0xb4) == 4 &&
           xtr_ram_read8(m, PEER + 0xb4) == 12 && xtr_ram_read8(m, 0x9202b0) == 12 &&
           trace.air_crashes == 1 && frame.z, "lower car crashes with peer credit and stops its sound");

    frame.pc = XTR_PEER_HIGHER;
    frame.d[2] = 4;
    xtr_ram_write16(m, PEER + 0x80, 4);
    xtr_ram_write16(m, SELF + 8, 0xfffe);
    xtr_vehicle_contact_step(&vehicle);
    expect(frame.pc == 0x913f36 && xtr_ram_read16(m, PEER + 4) == 20 &&
           trace.air_crashes == 2 && frame.z, "mirrored crash credits the moving car");
    return EXIT_SUCCESS;
}
