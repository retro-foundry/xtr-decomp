#include "startup_catalog.h"

#include <string.h>

enum {
    SEASON_COUNT = 0x52, CUP_COUNT = 0x54,
    MAX_SEASONS = 6, MAX_CUPS = 12, MAX_COURSES = 12, MAX_CARS = 80, MAX_MODULES = 16,
    NAME_BYTES = 32, COUNT_OFFSET = 0x20, COURSES_OFFSET = 0x22,
    COURSE_BYTES = 0x24, CUP_TUNING = 0x1d2, SEASON_TUNING = 0x3a,
    TUNING_ROW_BYTES = 8, LINE_BYTES = 255,
};

static void put_word(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)(n >> 8);
    p[1] = (uint8_t)n;
}

static uint16_t word(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static bool next_line(XtrCatalogText *source, XtrCatalogText *line)
{
    if (!source->size) return false;
    const uint8_t *lf = memchr(source->data, '\n', source->size);
    const size_t length = lf ? (size_t)(lf - source->data) : source->size;
    const size_t step = length + (lf != NULL);
    *line = (XtrCatalogText){source->data, length > LINE_BYTES ? LINE_BYTES : length};
    source->data += step;
    source->size -= step;
    return true;
}

static void skip_space(XtrCatalogText *text)
{
    while (text->size && (*text->data == ' ' || (*text->data >= '\t' && *text->data <= '\r'))) {
        ++text->data;
        --text->size;
    }
}

static XtrCatalogText token(XtrCatalogText *line)
{
    skip_space(line);
    XtrCatalogText t = {line->data, 0};
    while (t.size < line->size) {
        const uint8_t ch = t.data[t.size];
        if (!ch || ch == ' ' || (ch >= '\t' && ch <= '\r')) break;
        ++t.size;
    }
    line->data += t.size;
    line->size -= t.size;
    return t;
}

static bool equal(XtrCatalogText token, const char *key)
{
    for (size_t i = 0; i < token.size; ++i) {
        if (!key[i]) return false;
        uint8_t ch = token.data[i];
        if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 'a' + 'A');
        if (ch != (uint8_t)key[i]) return false;
    }
    return !key[token.size];
}

static bool number(XtrCatalogText *text, uint32_t *value)
{
    skip_space(text);
    if (!text->size) return false;
    const bool minus = *text->data == '-';
    if (minus || *text->data == '+') {
        ++text->data;
        --text->size;
    }
    if (!text->size || *text->data < '0' || *text->data > '9') return false;
    uint32_t result = 0;
    do {
        result = result * 10u + (uint32_t)(*text->data - '0');
        ++text->data;
        --text->size;
    } while (text->size && *text->data >= '0' && *text->data <= '9');
    *value = minus ? 0u - result : result;
    return true;
}

static bool tuning_row(XtrCatalogText line, uint8_t *row)
{
    for (unsigned i = 0; i < TUNING_ROW_BYTES; ++i) {
        uint32_t value;
        if (!number(&line, &value)) return false;
        row[i] = (uint8_t)value;
        if (i + 1 == TUNING_ROW_BYTES) break;
        if (!line.size || *line.data != ',') return false;
        ++line.data;
        --line.size;
    }
    return true;
}

static void put_name(uint8_t *dest, XtrCatalogText name, bool spaces, unsigned limit)
{
    memset(dest, 0, NAME_BYTES);
    if (name.size > limit) name.size = limit;
    for (size_t i = 0; i < name.size; ++i)
        dest[i] = spaces && name.data[i] == '_' ? ' ' : name.data[i];
}

typedef struct {
    XtrCatalogText name;
    uint32_t index, count;
} Group;

static bool group(XtrCatalogText *source, Group *out, const char *name_key,
                  const char *index_key, const char *count_key)
{
    XtrCatalogText line;
    unsigned fields = 0;
    while (fields != 7 && next_line(source, &line)) {
        const XtrCatalogText key = token(&line);
        if (equal(key, name_key)) {
            out->name = token(&line);
            if (out->name.size) fields |= 1;
        } else if (equal(key, index_key)) {
            if (number(&line, &out->index)) fields |= 2;
        } else if (equal(key, count_key)) {
            if (number(&line, &out->count)) fields |= 4;
        }
    }
    return fields == 7;
}

static bool course(XtrCatalogText *source, uint8_t *dest)
{
    XtrCatalogText line, name = {0}, kind = {0};
    uint32_t location = 0;
    unsigned fields = 0;
    while (fields != 7 && next_line(source, &line)) {
        const XtrCatalogText key = token(&line);
        if (equal(key, "RACENAME")) {
            name = token(&line);
            if (name.size) fields |= 1;
        } else if (equal(key, "RACETYPE")) {
            kind = token(&line);
            if (kind.size) fields |= 2;
        } else if (equal(key, "RACELOC")) {
            if (number(&line, &location)) fields |= 4;
        }
    }
    if (fields != 7) return false;
    put_name(dest, name, false, NAME_BYTES - 1);
    put_word(dest + 32, equal(kind, "BONUS"));
    put_word(dest + 34, location);
    return true;
}

static bool cup(XtrCatalogText *source, uint8_t *table, uint32_t cups)
{
    Group g = {0};
    if (!group(source, &g, "CUPNAME", "CUPNUMBER", "CUPRACES") ||
        !g.index || g.index > cups || !g.count || g.count > MAX_COURSES) return false;
    uint8_t *record = table + XTR_CATALOG_CUPS + (g.index - 1) * XTR_CATALOG_CUP_BYTES;
    if (word(record + COUNT_OFFSET)) return false;
    put_name(record, g.name, true, NAME_BYTES - 1);
    put_word(record + COUNT_OFFSET, g.count);
    for (uint32_t i = 0; i < g.count; ++i)
        if (!course(source, record + COURSES_OFFSET + i * COURSE_BYTES)) return false;

    static const char *keys[] = {"KTEASY", "KTMEDIUM", "KTHARD"};
    uint32_t rows[3] = {0};
    XtrCatalogText line;
    while (rows[0] < g.count || rows[1] < g.count || rows[2] < g.count) {
        if (!next_line(source, &line)) return false;
        const XtrCatalogText key = token(&line);
        for (unsigned i = 0; i < 3; ++i) if (equal(key, keys[i])) {
            if (rows[i] >= g.count || !tuning_row(line, record + CUP_TUNING +
                (i * MAX_COURSES + rows[i]) * TUNING_ROW_BYTES)) return false;
            ++rows[i];
            break;
        }
    }
    return true;
}

static bool season(XtrCatalogText *source, uint8_t *table, uint32_t seasons, uint32_t cups)
{
    Group g = {0};
    if (!group(source, &g, "SEASONNAME", "SEASONNUMBER", "SEASONCUPS") ||
        !g.index || g.index > seasons || !g.count || g.count > MAX_CUPS) return false;
    uint8_t *record = table + XTR_CATALOG_SEASONS + (g.index - 1) * XTR_CATALOG_SEASON_BYTES;
    if (word(record + COUNT_OFFSET)) return false;
    put_name(record, g.name, true, NAME_BYTES - 1);
    put_word(record + COUNT_OFFSET, g.count);

    XtrCatalogText line;
    for (uint32_t i = 0; i < g.count; ++i) {
        uint32_t ref;
        do {
            if (!next_line(source, &line)) return false;
        } while (!equal(token(&line), "RACECUP"));
        if (!number(&line, &ref) || !ref || ref > cups) return false;
        put_word(record + COURSES_OFFSET + i * 2, ref - 1);
        const uint8_t *cup_record = table + XTR_CATALOG_CUPS + (ref - 1) * XTR_CATALOG_CUP_BYTES;
        const uint16_t rounds = word(cup_record + COUNT_OFFSET);
        for (unsigned j = 0; j < rounds; ++j) {
            do {
                if (!next_line(source, &line)) return false;
            } while (!equal(token(&line), "KTCUP"));
            if (!tuning_row(line, record + SEASON_TUNING + (i * MAX_COURSES + j) * TUNING_ROW_BYTES))
                return false;
        }
    }
    return true;
}

bool xtr_catalog_season(uint8_t table[XTR_CATALOG_BYTES], XtrCatalogText source)
{
    uint32_t cups = 0, seasons = 0;
    bool have_cups = false, have_seasons = false;
    XtrCatalogText line;
    while ((!have_cups || !have_seasons) && next_line(&source, &line)) {
        const XtrCatalogText key = token(&line);
        if (equal(key, "NOCUPS")) have_cups = number(&line, &cups);
        if (equal(key, "NOSEASONS")) have_seasons = number(&line, &seasons);
    }
    if (!have_cups || !have_seasons || cups > MAX_CUPS || seasons > MAX_SEASONS) return false;
    put_word(table + SEASON_COUNT, seasons);
    put_word(table + CUP_COUNT, cups);
    memset(table + XTR_CATALOG_SEASONS, 0,
           XTR_CATALOG_CUPS + MAX_CUPS * XTR_CATALOG_CUP_BYTES - XTR_CATALOG_SEASONS);
    for (uint32_t i = 0; i < cups; ++i) if (!cup(&source, table, cups)) return false;
    for (uint32_t i = 0; i < seasons; ++i) if (!season(&source, table, seasons, cups)) return false;
    return true;
}

bool xtr_catalog_cars(uint8_t table[XTR_CATALOG_BYTES], XtrCatalogText source)
{
    static const unsigned fields[] = {0x18, 0x1a, 0x1e, 0x20, 0x22, 0x24, 0x26, 0x28, 0x2a};
    XtrCatalogText line;
    for (unsigned i = 0; i < MAX_CARS; ++i) {
        if (!next_line(&source, &line)) return false; /* Car heading. */
        uint8_t *car = table + XTR_CATALOG_CAR_TYPES + i * XTR_CATALOG_CAR_BYTES;
        for (unsigned j = 0; j < sizeof(fields) / sizeof(*fields); ++j) {
            uint32_t value;
            if (!next_line(&source, &line) || !number(&line, &value)) return false;
            if (j == 1) put_word(car + fields[j], value >> 16);
            put_word(car + fields[j] + (j == 1 ? 2 : 0), value);
        }
    }
    return true;
}

void xtr_catalog_modules(uint8_t table[XTR_CATALOG_BYTES], XtrCatalogText source)
{
    unsigned count = 0, fields = 0;
    XtrCatalogText line;
    while (count < MAX_MODULES && next_line(&source, &line)) {
        const XtrCatalogText key = token(&line);
        uint8_t *module = table + XTR_CATALOG_MODULES + count * XTR_CATALOG_MODULE_BYTES;
        if (equal(key, "MODNAME")) {
            const XtrCatalogText name = token(&line);
            if (!name.size) continue;
            put_name(module, name, false, XTR_MODULE_NAME_BYTES);
            fields |= 1;
        } else if (equal(key, "MODPATTERN")) {
            uint32_t value;
            if (!number(&line, &value)) continue;
            module[XTR_MODULE_NAME_BYTES] = (uint8_t)value;
            fields |= 2;
        }
        if (fields == 3) {
            fields = 0;
            ++count;
        }
    }
    put_word(table + XTR_CATALOG_MODULE_COUNT, count);
}
