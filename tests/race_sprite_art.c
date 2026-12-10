#include "race_sprite_art.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t ram[0x2000];

static uint8_t get_byte(void *context, uint32_t address)
{
    if (address >= sizeof ram) abort();
    return ((uint8_t *)context)[address];
}

static uint16_t get_word(void *context, uint32_t address)
{
    return (uint16_t)((unsigned)get_byte(context, address) << 8 | get_byte(context, address + 1));
}

static uint32_t get_long(void *context, uint32_t address)
{
    return (uint32_t)get_word(context, address) << 16 | get_word(context, address + 2);
}

static void word_at(uint32_t address, uint16_t value)
{
    ram[address] = (uint8_t)(value >> 8);
    ram[address + 1] = (uint8_t)value;
}

static void long_at(uint32_t address, uint32_t value)
{
    word_at(address, (uint16_t)(value >> 16));
    word_at(address + 2, (uint16_t)value);
}

static void descriptor(uint32_t at, uint16_t width, uint16_t height, uint32_t offset)
{
    word_at(at, width);
    word_at(at + 2, height);
    long_at(at + 4, offset);
}

static void expect(bool pass, const char *what)
{
    if (!pass) {
        fprintf(stderr, "race sprite art %s differs\n", what);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const XtrSpriteArtReader m = {ram, get_byte, get_word, get_long};
    XtrSpriteArtBanks banks = {0x300, 0x700, 0x500, 0x900, 0x1000, 0x200, false, true, 0x1200};
    const XtrSceneEntry entry = {0x100, {55, 10}};
    word_at(0x100, 0xb68e);
    word_at(0x102, 1);
    word_at(0x130, 1);
    word_at(0x160, 45);
    word_at(0x17a, 7);
    word_at(0x11e, 3);
    word_at(0x28c, 20);
    long_at(0x282, 0x100);
    word_at(0x286, 36);
    word_at(0x254, 2);
    word_at(0x262, 4);
    long_at(0x740, 0xa00);
    ram[0x300 + 37] = 0xfdu;
    descriptor(0xa18, 20, 21, 0x50);
    XtrSpriteArt got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && got.pose.car && got.pose.mirror && got.pose.depth == 36 &&
           got.pose.side == 0 && got.pose.elevation == 7 && got.pose.scale_bias == 3 &&
           got.pose.width == 20 && got.pose.height == 21 && got.pixels == 0xa50, "focused car lean");

    word_at(0x12c, 0xfffbu);
    expect(xtr_race_sprite_art(m, banks, entry).status == XTR_ART_SKIP, "car blink");
    word_at(0x12c, 0xfff8u);
    banks.extra_view = true;
    expect(xtr_race_sprite_art(m, banks, entry).status == XTR_ART_SKIP, "camera-only car");
    word_at(0x112, 20);
    word_at(0x114, 1);
    descriptor(0x518, 35, 36, 0x100);
    got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && !got.pose.mirror && got.pose.width == 35 &&
           got.pose.depth == 36 && got.pixels == 0x600, "finish animation");
    word_at(0x112, 19);
    expect(xtr_race_sprite_art(m, banks, entry).status == XTR_ART_SKIP, "hidden car mode");

    memset(ram + 0x100, 0, 0x100);
    word_at(0x102, 10);
    long_at(0x108, 0xb00);
    word_at(0xb0e, 0xffffu);
    word_at(0xb10, 99);
    long_at(0xb1a, 0xa00);
    word_at(0xa02, 1);
    descriptor(0xa10, 17, 18, 0x92);
    ram[0x300 + 340] = 0x80;
    got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && !got.pose.car && got.pose.mirror && got.pose.elevation == 3 &&
           got.pose.depth == 55 && got.pose.side == 10 && got.pose.width == 17 &&
           got.pixels == 0xa92, "directional static prop");

    word_at(0x100, 0xffffu);
    word_at(0x106, 257);
    long_at(0x108, 2);
    long_at(0x8fc, 0xa00);
    got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && !got.pose.mirror && got.pose.elevation == 2 &&
           got.pixels == 0xa92, "numbered effect descriptor");

    word_at(0x100, 0);
    word_at(0x10e, 0xfc18u);
    long_at(0x108, 0xb00);
    descriptor(0xb00, 11, 12, 0x34);
    got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && got.pose.width == 11 && got.pose.height == 12 &&
           got.pixels == 0x1034, "external graphic pool");
    /* data_1's caphit.obj: the kind-5 debris uses this 637-byte OBJX
     * variant. Its first word is a frame count, not sprite width. */
    word_at(0x100, 5);
    word_at(0x10e, 1);
    long_at(0x12e2, 0xb00);
    long_at(0x13b2, 637);
    word_at(0xb00, 1);
    word_at(0xb02, 0);
    descriptor(0xb08, 23, 27, 16);
    got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && got.pose.width == 23 && got.pose.height == 27 &&
           got.pixels == 0xb10, "OBJX debris frame table");
    long_at(0x13b2, 636);
    expect(xtr_race_sprite_art(m, banks, entry).status == XTR_ART_INVALID_FRAME, "truncated OBJX pixels");
    word_at(0xb00, 21);
    word_at(0xb02, 23);
    got = xtr_race_sprite_art(m, banks, entry);
    expect(got.status == XTR_ART_DRAW && got.pose.width == 21 && got.pose.height == 23 &&
           got.pixels == 0xb04, "inline OBJX debris");

    word_at(0x100, 27);
    expect(xtr_race_sprite_art(m, banks, entry).status == XTR_ART_INVALID_FRAME, "frame range");
    word_at(0x102, 0);
    expect(xtr_race_sprite_art(m, banks, entry).status == XTR_ART_SKIP, "inactive object");
    return EXIT_SUCCESS;
}
