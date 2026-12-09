#include "native_storage.h"
#include "program_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "program_data.c:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)

typedef struct {
    XtrNativeStorage storage;
    uint32_t rejected;
    unsigned copied;
} Target;

static bool contains(void *context, uint32_t base, uint32_t size)
{
    const Target *t = context;
    return base != t->rejected && xtr_storage_read_span(&t->storage, base, size) != NULL;
}

static bool copy(void *context, uint32_t base, const uint8_t *data, uint32_t size)
{
    Target *t = context;
    ++t->copied;
    return xtr_storage_load(&t->storage, base, data, size);
}

static void input_word(uint8_t *bytes, unsigned at, uint32_t value)
{
    bytes[at] = (uint8_t)(value >> 24);
    bytes[at + 1] = (uint8_t)(value >> 16);
    bytes[at + 2] = (uint8_t)(value >> 8);
    bytes[at + 3] = (uint8_t)value;
}

static void exercise_errors(void)
{
    uint8_t data[57] = {'X','T','R','P'};
    input_word(data, 4, 1);
    input_word(data, 8, 0x1008);
    input_word(data, 12, 2);
    input_word(data, 16, 0x1000);
    input_word(data, 20, 12);
    input_word(data, 24, 12);
    input_word(data, 28, (0x2000 + 4) / 4);
    input_word(data, 32, 0xa1b2c3d4);
    input_word(data, 36, 0x2000);
    input_word(data, 40, 12);
    input_word(data, 44, 12);
    input_word(data, 52, 0x01aabbff);
    XtrProgramData parsed;
    CHECK(xtr_program_parse(&parsed, data, 56) == XTR_PROGRAM_OK);
    CHECK(parsed.entry == 0x1008 && parsed.count == 2 && parsed.hunks[1].offset == 44);
    CHECK(xtr_program_parse(&parsed, data, 12) == XTR_PROGRAM_HEADER);
    CHECK(xtr_program_parse(&parsed, data, 31) == XTR_PROGRAM_TRUNCATED);
    CHECK(xtr_program_parse(&parsed, data, 55) == XTR_PROGRAM_SPAN);
    CHECK(xtr_program_parse(&parsed, data, 57) == XTR_PROGRAM_ENTRY);

    static const struct { unsigned at; uint32_t bad, restored; XtrProgramStatus error; } errors[] = {
        {4, 2, 1, XTR_PROGRAM_HEADER}, {12, 0, 2, XTR_PROGRAM_COUNT}, {12, 33, 2, XTR_PROGRAM_COUNT},
        {8, 0x1004, 0x1008, XTR_PROGRAM_ENTRY}, {16, 0x1001, 0x1000, XTR_PROGRAM_SPAN},
        {16, 0xfffffffcu, 0x1000, XTR_PROGRAM_SPAN}, {16, XTR_RACE_END - 4, 0x1000, XTR_PROGRAM_SPAN},
        {20, 0x1000000, 12, XTR_PROGRAM_SPAN}, {20, 8, 12, XTR_PROGRAM_SPAN},
        {24, 16, 12, XTR_PROGRAM_SPAN}, {36, 0x1004, 0x2000, XTR_PROGRAM_OVERLAP},
        {28, 0, (0x2000 + 4) / 4, XTR_PROGRAM_LINK}, {48, 1, 0, XTR_PROGRAM_LINK},
    };
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        input_word(data, errors[i].at, errors[i].bad);
        CHECK(xtr_program_parse(&parsed, data, 56) == errors[i].error);
        CHECK(parsed.entry == 0x1008 && parsed.count == 2 && parsed.hunks[1].start == 0x2000);
        input_word(data, errors[i].at, errors[i].restored);
    }

    XtrProgramPool pools[] = {{0x1000, 12}, {0x2000, 12}};
    CHECK(xtr_program_check_pools(&parsed, pools, 2) == XTR_PROGRAM_OK);
    CHECK(xtr_program_check_pools(&parsed, pools, 1) == XTR_PROGRAM_OUTSIDE_POOL);
    pools[1].base += 4;
    CHECK(xtr_program_check_pools(&parsed, pools, 2) == XTR_PROGRAM_OUTSIDE_POOL);

    Target target = {.rejected = 0x2000};
    CHECK(xtr_storage_create(&target.storage));
    const XtrProgramTarget dest = {&target, contains, copy};
    CHECK(xtr_program_install(&parsed, dest) == XTR_PROGRAM_UNMAPPED);
    CHECK(target.copied == 0 && *xtr_storage_read_span(&target.storage, 0x1003, 1) == 0);
    target.rejected = UINT32_MAX;
    CHECK(xtr_program_install(&parsed, dest) == XTR_PROGRAM_OK && target.copied == 2);
    CHECK(memcmp(xtr_storage_read_span(&target.storage, 0x1000, 12), data + 24, 12) == 0);
    CHECK(memcmp(xtr_storage_read_span(&target.storage, 0x2000, 12), data + 44, 12) == 0);
    xtr_storage_destroy(&target.storage);
}

static void check_bundled(const char *path, uint32_t entry, uint32_t count)
{
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && length <= XTR_RACE_END && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    XtrProgramData image;
    CHECK(xtr_program_parse(&image, bytes, (size_t)length) == XTR_PROGRAM_OK);
    CHECK(image.entry == entry && image.count == count);
    if (entry == 0x8dce40) {
        const XtrProgramPool pools[] = {{0xf158, 0x3000}, {0x8dce38, 0x47000}};
        CHECK(xtr_program_check_pools(&image, pools, 2) == XTR_PROGRAM_OK);
    }
    Target target = {.rejected = UINT32_MAX};
    CHECK(xtr_storage_create(&target.storage));
    CHECK(xtr_program_install(&image, (XtrProgramTarget){&target, contains, copy}) == XTR_PROGRAM_OK);
    for (uint32_t i = 0; i < image.count; ++i) {
        const XtrProgramHunk h = image.hunks[i];
        const uint8_t *dest = xtr_storage_read_span(&target.storage, h.start, h.size);
        CHECK(dest && memcmp(dest, bytes + h.offset, h.size) == 0);
    }
    printf("%u sections at entry %08x staged byte for byte\n", image.count, (unsigned)entry);
    xtr_storage_destroy(&target.storage);
    free(bytes);
}

int main(int argc, char **argv)
{
    CHECK(argc == 3);
    exercise_errors();
    check_bundled(argv[1], 0x86c008, 17);
    check_bundled(argv[2], 0x8dce40, 8);
    return EXIT_SUCCESS;
}
