#include "race_display_config.h"
#include "race_extra_view.h"
#include "race_projection.h"
#include "race_ram.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

enum { BASE = 0x8d0000, FIRST_ALLOC = 0x930000, PROJECTION = 0x8e4170, BANKS = 0x902224, PROFILE = 0x8df8a8 };
typedef struct { uint32_t address, bytes; bool fast; } Allocation;
typedef struct {
    uint32_t next;
    unsigned count;
    Allocation request[12];
    uint8_t ram[0x200000];
} Fixture;
static Fixture fixture;

static uint8_t *mapped(void *context, uint32_t address, uint32_t bytes)
{
    Fixture *f = context;
    const uint32_t offset = address - BASE;
    if (offset >= sizeof f->ram || bytes > sizeof f->ram - offset) abort();
    return f->ram + offset;
}

static uint32_t allocate(void *context, uint32_t bytes, bool fast)
{
    Fixture *f = context;
    if (f->count >= sizeof f->request / sizeof *f->request) abort();
    const uint32_t address = f->next;
    f->next += bytes;
    f->request[f->count++] = (Allocation){address, bytes, fast};
    memset(mapped(context, address, bytes), 0x5a, bytes);
    return address;
}

int main(void)
{
    const XtrDisplayConfig display = {.memory = {.context = &fixture, .memory = mapped}, .allocate = allocate};
    const XtrEffectMemory m = display.memory;
    XtrCallbackState f = {0};
    xtr_ram_write16(m, 0x8e141c, 1);
    xtr_ram_write16(m, 0x8dfa68, 0);
    xtr_ram_write16(m, 0x8df34c, 128);
    const uint16_t short_view[] = {64, 45, 320, 1, 2, 2, 3};
    for (unsigned i = 0; i < sizeof short_view / sizeof *short_view; ++i)
        xtr_ram_write16(m, PROFILE + 2u * i, short_view[i]);
    CHECK(!xtr_display_choose_profile(&f, m).reason);
    CHECK(f.a[0] == PROFILE && f.a[1] == PROFILE && xtr_ram_read32(m, 0x8df6e4) == PROFILE);
    CHECK(xtr_ram_read16(m, 0x8e1428) == 160 && xtr_ram_read16(m, 0x8e142a) == 128 &&
          xtr_ram_read16(m, 0x8e1438) == 64 && xtr_ram_read16(m, 0x91f77c) == 0x400f);

    fixture.next = FIRST_ALLOC;
    xtr_display_create_workspace(&f, &display);
    CHECK(fixture.count == 9 && fixture.request[0].bytes == 0x1f40 && fixture.request[1].bytes == 0x8110);
    CHECK(xtr_ram_read32(m, BANKS + 9u * 4u) == fixture.request[5].address && fixture.request[5].bytes == 0x2800);
    CHECK(xtr_ram_read32(m, BANKS + 3u * 4u) == fixture.request[6].address + 16u);
    xtr_display_clear_banks(&f, m);
    CHECK(xtr_ram_read8(m, fixture.request[2].address) == 0 && xtr_ram_read8(m, fixture.request[5].address) == 0);
    CHECK(xtr_ram_read8(m, fixture.request[6].address + 15u) == 0x5a &&
          xtr_ram_read8(m, fixture.request[6].address + 16u) == 0);

    const uint32_t end = PROJECTION + 63u * 8u;
    xtr_ram_write32(m, end + 4, 0xa52a32f0u);
    CHECK(!xtr_display_build_projection(&f, m).reason);
    CHECK(xtr_ram_read32(m, PROJECTION) == 12032 && xtr_ram_read32(m, PROJECTION + 4) == 0x5726);
    CHECK(xtr_ram_read32(m, end) == XTR_PROJECTION_END && xtr_ram_read32(m, end + 4) == 0xa52a32f0u);
    CHECK(xtr_ram_read16(m, 0x8e14da) == 61 && xtr_ram_read16(m, 0x8e14dc) == 66 &&
          xtr_ram_read32(m, 0x8e14de) == 9920 && f.d[7] == 0xffffu);
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t address = fixture.request[6 + i].address + 16u;
        CHECK(f.a[i] == address - 8u);
        for (unsigned offset = 2; offset <= 8; offset += 2)
            CHECK(xtr_ram_read16(m, address - offset) == 127);
    }
    xtr_ram_write16(m, XTR_RACE_LOCAL_VIEWS, 3);
    xtr_display_reset_dirty_rows(m, 83);
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t address = fixture.request[6 + i].address + 16u;
        CHECK(xtr_ram_read16(m, address - 12) == 83 && xtr_ram_read16(m, address - 16) == 0x5a5a);
    }
    xtr_ram_write16(m, XTR_EXTRA_VIEW_CONFIG, 1);
    xtr_display_reset_dirty_rows(m, 63);
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t address = fixture.request[6 + i].address + 16u;
        for (unsigned offset = 2; offset <= 16; offset += 2)
            CHECK(xtr_ram_read16(m, address - offset) == 63);
    }

    fixture.count = 0;
    fixture.next = FIRST_ALLOC;
    xtr_ram_write16(m, 0x8e144c, 1);
    xtr_ram_write16(m, 0x8e143e, 0x8000);
    xtr_display_allocate_banks(&f, &display);
    CHECK(fixture.count == 10 && fixture.request[7].fast && fixture.request[9].bytes == 0x14010);
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(xtr_ram_read32(m, BANKS + 4u * (3u + i)) == fixture.request[7 + i].address + 16u);
        CHECK(xtr_ram_read32(m, BANKS + 4u * (6u + i)) == fixture.request[3 + i].address + 16u);
    }
    return EXIT_SUCCESS;
}
