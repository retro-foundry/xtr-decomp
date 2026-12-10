#include "game_runtime.h"

#include <stdarg.h>
#include <stdio.h>

void xtr_game_course_name(const XtrGame *g, char out[XTR_GAME_COURSE_NAME_BYTES])
{
    const uint32_t address = xtr_storage_peek32(&g->storage, 0x878556);
    unsigned i = 0;
    if (address >= XTR_LOW_END && address < XTR_RACE_END - 32) {
        for (; i < 32; ++i) {
            const uint8_t ch = xtr_storage_peek8(&g->storage, address + i);
            if (ch < 32 || ch >= 127 || ch == '"' || ch == '\\') break;
            out[i] = (char)ch;
        }
    }
    out[i] = '\0';
}

typedef struct {
    char data[4096];
    size_t length;
    bool truncated;
} Report;

static void append(Report *r, const char *format, ...)
{
    if (r->truncated) return;
    const size_t room = sizeof r->data - r->length;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(r->data + r->length, room, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= room) r->truncated = true;
    else r->length += (size_t)n;
}

void xtr_game_save_crash(const XtrGame *g, const char *reason, bool has_address, uint32_t address)
{
    if (!g || !g->save[0]) return;
    Report report = {0};
    char course[XTR_GAME_COURSE_NAME_BYTES];
    xtr_game_course_name(g, course);
    const XtrNativeStorage *s = &g->storage;
    const XtrCallbackState *f = &g->frame;
    append(&report, "XTR crash report (v1)\nError: %s", reason);
    if (has_address) append(&report, " at $%x", address);
    append(&report, "\nCourse: %s\nEngine class: %u  Menu state: %u\n", course[0] ? course : "(none)",
           (unsigned)xtr_storage_peek16(s, 0x8785f4), (unsigned)xtr_storage_peek16(s, 0x876894));
    append(&report, "Guest PC: $%x  Last native entry: $%x\nA4: $%x  A7: $%x  Stack top: $%x\n",
           f->pc, g->last_entry, f->a[4], f->a[7], xtr_storage_peek32(s, f->a[7]));
    if (g->racing) {
        append(&report, "Race field: %u  Published frames: %u\n", xtr_storage_peek32(s, 0x8e14b6), g->race_frames);
        const unsigned count = xtr_storage_peek16(s, 0x8e1422);
        for (unsigned i = 0; i < count && i < 8; ++i) {
            const uint32_t car = 0x8e16da + i * 0xe2;
            append(&report, "Car %u %s  mode %u  surface effect %u  height %d  item %d  position $%x,$%x\n",
                   i + 1, xtr_storage_peek16(s, car + 2) ? "human" : "CPU",
                   (unsigned)xtr_storage_peek16(s, car + 4), (unsigned)xtr_storage_peek16(s, car + 0x34),
                   (int)(int16_t)xtr_storage_peek16(s, car + 6), (int)(int16_t)xtr_storage_peek16(s, car + 0x2c),
                   xtr_storage_peek32(s, car + 0x6c), xtr_storage_peek32(s, car + 0x70));
        }
    }
    static const char name[] = "last-crash.txt";
    if (!report.truncated && xtr_asset_write_setting(&g->services.roots, name,
            (const uint8_t *)report.data, report.length) == XTR_FILE_OK)
        fprintf(stderr, "Saved XTR crash report to %s/%s\n", g->save, name);
    else
        fprintf(stderr, "Could not save XTR crash report in %s\n", g->save);
}
