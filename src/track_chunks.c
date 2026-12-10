#include "track_chunks.h"

#include <string.h>

enum {
    WIDTH = 0, HEIGHT = 2, START_X = 4, START_Z = 0x24, START_YAW = 0x44,
    WORLD_BOUNDS = 0x54, TILE_MAP = 0x5c, SURFACE_MAP = 0x64, ANIMATIONS = 0x68,
    PALETTE = 0x78, HORIZON = 0x7c, GROUND = 0x80, PALETTE_RANGES = 0x84,
    PALETTE_RANGE_COUNT = 0xa4, PATH = 0xa6, JUMPS = 0xaa, WEAPONS = 0xae,
    ROUTE = 0xb2, WALLS = 0xb6, PATH_COUNT = 0xba, ROUTE_COUNT = 0xbc,
    OBJECT_COUNT = 0xbe, PROTOTYPE_COUNT = 0xc0, OBJECTS = 0xc2, PROTOTYPES = 0xc6,
    SHAPES = 0xca, VARIANTS = XTR_COURSE_VARIANTS, ANIMATED_SHAPES = 0xfa, BACKGROUND = 0x70, BACKGROUND_COLUMNS = 0x74,
    DEFAULT_TILE = 0x112, TITLE = 0x116, HEADER_OPTIONS = 0x13e, CAMERA_COUNT = 0x144,
    CAMERAS = 0x146, SFX_BODY = 0x14a, SFX_RECORDS = 0x14e, TILE_BANKS = 0x152,
    WALL_COUNT = 0x16e, BACKGROUND_BYTES = 0x172, ANIMATION_BYTES = 0x176,
    PALETTE_RANGE_SIZES = 0x17a, SHAPE_SIZES = 0x19a, VARIANT_SIZES = XTR_COURSE_VARIANT_SIZES,
    SFX_BODY_BYTES = 0x1ca, SFX_RECORD_BYTES = 0x1ce, TILE_LOOKUP = 0x6c, WALL_LOOKUP = 0x60,
    PROTOTYPE_BYTES = 36, PROTOTYPE_SLOTS = XTR_COURSE_OBJECT_SLOTS
};

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)be16(p) << 16 | be16(p + 2);
}

static void set16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void set32(uint8_t *p, uint32_t value)
{
    set16(p, (uint16_t)(value >> 16));
    set16(p + 2, (uint16_t)value);
}

void xtr_register_track_session(uint8_t session[12], uint32_t settings, uint32_t retry, uint32_t settled)
{
    /* $9fd268: the course and Race services share the caller's settings. */
    set32(session, settings);
    set32(session + 4, retry);
    set32(session + 8, settled);
}

static const uint8_t *take(XtrTrackStream *stream, size_t size)
{
    if (stream->offset > stream->size || size > stream->size - stream->offset)
        return NULL;
    const uint8_t *bytes = stream->bytes + stream->offset;
    stream->offset += size;
    return bytes;
}

static XtrTrackDecodeResult read_bytes(XtrTrackStream *stream, uint8_t *dest, size_t size)
{
    const uint8_t *bytes = take(stream, size);
    if (!bytes)
        return XTR_TRACK_SHORT_READ;
    memcpy(dest, bytes, size);
    return XTR_TRACK_DECODED;
}

static uint8_t *new_buffer(XtrTrackDecode *decode, unsigned descriptor_field, uint32_t size)
{
    const uint32_t address = decode->allocate(decode->context, size);
    set32(decode->descriptor + descriptor_field, address);
    return address ? decode->memory(decode->context, address, size) : NULL;
}

static XtrTrackDecodeResult load_buffer(XtrTrackDecode *decode, XtrTrackStream *stream,
                                        unsigned descriptor_field, uint32_t size)
{
    uint8_t *out = new_buffer(decode, descriptor_field, size);
    return out ? read_bytes(stream, out, size) : XTR_TRACK_ALLOCATION_FAILED;
}

static XtrTrackDecodeResult read_header(XtrTrackDecode *decode, XtrTrackStream *stream)
{
    uint8_t *h = decode->header, *d = decode->descriptor;
    if (read_bytes(stream, h, XTR_TRACK_HEADER_BYTES) != XTR_TRACK_DECODED)
        return XTR_TRACK_SHORT_READ;
    memcpy(d + WIDTH, h + 4, 2);
    memcpy(d + HEIGHT, h + 6, 2);
    memcpy(d + START_X, h + 0x14, 4);
    memcpy(d + START_Z, h + 0x18, 4);
    memcpy(d + START_YAW, h + 0x1c, 2);
    memcpy(d + WORLD_BOUNDS, h + 0x0c, 8);
    set32(d + DEFAULT_TILE, be16(h + 0x1e));
    const uint8_t *zero = memchr(h + 0x22, 0, 40);
    const size_t title_bytes = zero ? (size_t)(zero - (h + 0x22)) : 40;
    memset(d + TITLE, 0, 40);
    memcpy(d + TITLE, h + 0x22, title_bytes);
    memcpy(d + HEADER_OPTIONS, h + 0x4a, 6);
    return XTR_TRACK_DECODED;
}

static XtrTrackDecodeResult read_tiles(XtrTrackDecode *decode, XtrTrackStream *stream)
{
    if (decode->tile_margin_bytes % 8u || decode->tile_margin_bytes > UINT32_MAX - XTR_TRACK_TILE_COUNT * 4u)
        return XTR_TRACK_SHORT_READ;
    const uint32_t bytes = XTR_TRACK_TILE_COUNT * 4u + decode->tile_margin_bytes;
    uint8_t *out = new_buffer(decode, TILE_MAP, bytes);
    if (!out) return XTR_TRACK_ALLOCATION_FAILED;

    /* Two equal padding strips use the tile specified in XHDR, not
     * necessarily tile zero. The descriptor points at the unpadded map. */
    const uint32_t inset = decode->tile_margin_bytes / 2u;
    const uint32_t filler = be16(decode->header + 0x20);
    for (uint32_t i = 0; i < bytes; i += 4u)
        set32(out + i, filler);
    set32(decode->descriptor + TILE_MAP, be32(decode->descriptor + TILE_MAP) + inset);

    const uint8_t *tiles = take(stream, XTR_TRACK_TILE_COUNT);
    if (!tiles) return XTR_TRACK_SHORT_READ;
    for (uint32_t i = 0; i < XTR_TRACK_TILE_COUNT; ++i)
        set32(out + inset + i * 4u, tiles[i]);
    return XTR_TRACK_DECODED;
}

static XtrTrackDecodeResult read_counted(XtrTrackDecode *decode, XtrTrackStream *stream,
                                        unsigned address_field, unsigned count_field, uint32_t stride,
                                        bool wall_count, bool object_sentinel)
{
    const uint8_t *prefix = take(stream, wall_count ? 6 : 2);
    if (!prefix) return XTR_TRACK_SHORT_READ;
    uint16_t count = be16(prefix);
    if (wall_count) count = (uint16_t)(count + be16(prefix + 2) + be16(prefix + 4));
    if (!count) return XTR_TRACK_DECODED;
    const uint32_t payload = (uint32_t)count * stride;
    uint8_t *out = new_buffer(decode, address_field, payload + (object_sentinel ? 4u : 0u));
    if (!out) return XTR_TRACK_ALLOCATION_FAILED;
    if (wall_count) set32(decode->descriptor + count_field, count);
    else if (count_field) set16(decode->descriptor + count_field, count);
    if (object_sentinel) set32(out + payload, UINT32_MAX);
    return read_bytes(stream, out, payload);
}

static XtrTrackDecodeResult read_prototypes(XtrTrackDecode *decode, XtrTrackStream *stream)
{
    uint8_t *out = new_buffer(decode, PROTOTYPES, PROTOTYPE_BYTES * PROTOTYPE_SLOTS);
    if (!out) return XTR_TRACK_ALLOCATION_FAILED;
    if (read_bytes(stream, out, PROTOTYPE_BYTES * PROTOTYPE_SLOTS) != XTR_TRACK_DECODED)
        return XTR_TRACK_SHORT_READ;
    uint16_t used = 0;
    for (; used < PROTOTYPE_SLOTS && be32(out + 0x1a); ++used, out += PROTOTYPE_BYTES) {
        set16(out, 0);
        set16(out + 8, 0);
    }
    set16(decode->descriptor + PROTOTYPE_COUNT, used);
    return XTR_TRACK_DECODED;
}

static XtrTrackDecodeResult read_palette_range(XtrTrackDecode *decode, XtrTrackStream *stream, uint32_t bytes)
{
    uint8_t *d = decode->descriptor;
    const uint16_t used = be16(d + PALETTE_RANGE_COUNT);
    if (used >= (PALETTE_RANGE_COUNT - PALETTE_RANGES) / 4)
        return XTR_TRACK_SHORT_READ;
    uint8_t *out = new_buffer(decode, PALETTE_RANGES + used * 4u, bytes);
    if (!out) return XTR_TRACK_ALLOCATION_FAILED;
    set32(d + PALETTE_RANGE_SIZES + used * 4u, bytes);
    set16(d + PALETTE_RANGE_COUNT, (uint16_t)(used + 1));
    return read_bytes(stream, out, bytes);
}

static XtrTrackDecodeResult read_kart_starts(XtrTrackDecode *decode, XtrTrackStream *stream)
{
    for (unsigned i = 0; i < 8; ++i) {
        const uint8_t *entry = take(stream, 10);
        if (!entry) return XTR_TRACK_SHORT_READ;
        memcpy(decode->descriptor + START_X + 4u * i, entry, 4);
        memcpy(decode->descriptor + START_Z + 4u * i, entry + 4, 4);
        memcpy(decode->descriptor + START_YAW + 2u * i, entry + 8, 2);
    }
    return XTR_TRACK_DECODED;
}

static bool read_named_asset(XtrTrackDecode *decode, const char *directory, const uint8_t name[32],
                             XtrTrackAsset *asset)
{
    char path[sizeof "Backgrounds/" + 32];
    const size_t prefix = strlen(directory);
    const uint8_t *end = memchr(name, 0, 32);
    if (!end) return false;
    const size_t size = (size_t)(end - name);
    memcpy(path, directory, prefix);
    memcpy(path + prefix, name, size + 1);
    return decode->read_asset(decode->context, path, asset) && asset->size && asset->size <= UINT32_MAX;
}

static XtrTrackDecodeResult read_object_assets(XtrTrackDecode *decode, XtrTrackStream *stream,
                                              unsigned address_field, unsigned size_field)
{
    enum { object_slots = 6, name_bytes = 32 };
    const uint8_t *names = take(stream, object_slots * name_bytes);
    if (!names) return XTR_TRACK_SHORT_READ;
    for (unsigned slot = 0; slot < object_slots && names[slot * name_bytes]; ++slot) {
        XtrTrackAsset asset;
        if (!read_named_asset(decode, "Objects/", names + slot * name_bytes, &asset))
            return XTR_TRACK_NAMED_FAILED;
        set32(decode->descriptor + size_field + 4u * slot, (uint32_t)asset.size);
        uint8_t *out = new_buffer(decode, address_field + 4u * slot, (uint32_t)asset.size);
        if (!out) return XTR_TRACK_ALLOCATION_FAILED;
        memcpy(out, asset.bytes, asset.size);
    }
    return XTR_TRACK_DECODED;
}

static XtrTrackDecodeResult read_background(XtrTrackDecode *decode, XtrTrackStream *stream)
{
    enum { background_width = 720, background_height = 30 };
    const uint8_t *name = take(stream, 32);
    if (!name) return XTR_TRACK_SHORT_READ;
    if (!name[0]) return XTR_TRACK_NO_BACKGROUND;
    XtrTrackAsset asset;
    if (!read_named_asset(decode, "Backgrounds/", name, &asset) || asset.size < background_width * background_height)
        return XTR_TRACK_NAMED_FAILED;
    const uint32_t bytes = (uint32_t)asset.size;
    set32(decode->descriptor + BACKGROUND_BYTES, bytes);
    uint8_t *raw = new_buffer(decode, BACKGROUND, bytes);
    if (!raw) return XTR_TRACK_ALLOCATION_FAILED;
    memcpy(raw, asset.bytes, bytes);
    uint8_t *columns = new_buffer(decode, BACKGROUND_COLUMNS, bytes);
    if (!columns) return XTR_TRACK_ALLOCATION_FAILED;
    for (size_t x = 0; x < background_width; ++x)
        for (size_t y = 0; y < background_height; ++y)
            columns[x * background_height + y] = raw[y * background_width + x];
    return XTR_TRACK_DECODED;
}

#define TAG(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))

static XtrTrackDecodeResult read_chunk(XtrTrackDecode *decode, XtrTrackStream *stream, uint32_t tag, uint32_t size)
{
    switch (tag) {
    case TAG('X','H','D','R'): return read_header(decode, stream);
    case TAG('T','R','A','K'): return read_tiles(decode, stream);
    case TAG('S','U','R','F'): return load_buffer(decode, stream, SURFACE_MAP, XTR_TRACK_SURFACE_BYTES);
    case TAG('A','N','I','M'): {
        uint8_t *out = new_buffer(decode, ANIMATIONS, size);
        if (!out) return XTR_TRACK_ALLOCATION_FAILED;
        set32(decode->descriptor + ANIMATION_BYTES, size);
        return read_bytes(stream, out, size);
    }
    case TAG('P','A','T','H'): return read_counted(decode, stream, PATH, PATH_COUNT, 16, false, false);
    case TAG('J','U','M','P'): return read_counted(decode, stream, JUMPS, 0, 4, false, false);
    case TAG('W','E','P','N'): return read_counted(decode, stream, WEAPONS, 0, 4, false, false);
    case TAG('R','O','U','T'): return read_counted(decode, stream, ROUTE, ROUTE_COUNT, 16, false, false);
    case TAG('B','N','D','S'): return read_counted(decode, stream, WALLS, WALL_COUNT, 16, true, false);
    case TAG('O','B','J','S'): return read_counted(decode, stream, OBJECTS, OBJECT_COUNT, 16, false, true);
    case TAG('P','R','O','T'): return read_prototypes(decode, stream);
    case TAG('T','I','L','E'):
        /* The archived record declares six names, but the loader reads seven. */
        return read_bytes(stream, decode->tile_names, XTR_TRACK_TILES_NAME_BYTES);
    case TAG('C','M','A','P'): return load_buffer(decode, stream, PALETTE, 1024);
    case TAG('H','O','R','Z'): return load_buffer(decode, stream, HORIZON, 1024);
    case TAG('G','R','N','D'): return load_buffer(decode, stream, GROUND, 1024);
    case TAG('C','R','N','G'):
    case TAG('D','R','N','G'): return read_palette_range(decode, stream, size);
    case TAG('C','A','M','S'): return read_counted(decode, stream, CAMERAS, CAMERA_COUNT, 4, false, false);
    case TAG('K','A','R','T'): return read_kart_starts(decode, stream);
    case TAG('S','S','F','X'): return read_bytes(stream, decode->sound_name, XTR_TRACK_SOUND_NAME_BYTES);
    case TAG('O','B','J','N'): return read_object_assets(decode, stream, SHAPES, SHAPE_SIZES);
    case TAG('O','B','J','X'): return read_object_assets(decode, stream, VARIANTS, VARIANT_SIZES);
    case TAG('B','N','A','M'): return read_background(decode, stream);
    default:
        /* Optional data such as trailing PENS is skipped to physical EOF. */
        stream->offset += size <= stream->size - stream->offset ? size : stream->size - stream->offset;
        return XTR_TRACK_DECODED;
    }
}

XtrTrackDecodeResult xtr_decode_track_chunks(XtrTrackDecode *decode, XtrTrackStream *stream)
{
    while (stream->offset < stream->size) {
        const uint8_t *header = take(stream, 8);
        if (!header) return XTR_TRACK_SHORT_READ;
        const XtrTrackDecodeResult result = read_chunk(decode, stream, be32(header), be32(header + 4));
        if (result != XTR_TRACK_DECODED) return result;
    }
    return XTR_TRACK_DECODED;
}

XtrCourseError xtr_load_track_file(XtrTrackDecode *decode, XtrTrackAsset file)
{
    /* $9fba46/$9fbdd0: FORM length does not bound the chunk cursor. */
    XtrTrackStream stream = {file.bytes, file.size, 0};
    const uint8_t *header = take(&stream, 12);
    if (!header)
        return XTR_COURSE_BAD_DATA;
    if (memcmp(header, "FORM", 4) || memcmp(header + 8, "XTRK", 4))
        return XTR_COURSE_WRONG_FORMAT;
    switch (xtr_decode_track_chunks(decode, &stream)) {
    case XTR_TRACK_SHORT_READ: return XTR_COURSE_BAD_DATA;
    case XTR_TRACK_ALLOCATION_FAILED: return XTR_COURSE_NO_MEMORY;
    case XTR_TRACK_NAMED_FAILED: return XTR_COURSE_RESOURCE_MISSING;
    case XTR_TRACK_NO_BACKGROUND: // The original stops decoding on an empty BNAM.
    case XTR_TRACK_DECODED: break;
    }
    const XtrTrackDecodeResult walls = xtr_index_track_walls(decode);
    if (walls == XTR_TRACK_ALLOCATION_FAILED)
        return XTR_COURSE_NO_MEMORY;
    if (walls != XTR_TRACK_DECODED || !xtr_resolve_track_objects(decode))
        return XTR_COURSE_BAD_DATA;
    return XTR_COURSE_OK;
}

XtrCourseError xtr_load_track_sound(XtrTrackDecode *decode, XtrTrackAsset file,
                                  uint32_t (*allocate_samples)(void *, uint32_t))
{
    /* $9fcb60/$9fcbd0: 29 six-byte rows fill slots 1 through 29.
     * SBLK advertises a size, but the original reads exactly these rows. */
    XtrTrackStream stream = {file.bytes, file.size, 0};
    const uint8_t *chunk = take(&stream, 8);
    if (!chunk || memcmp(chunk, "SBLK", 4))
        return XTR_COURSE_BAD_DATA;
    uint8_t *d = decode->descriptor;
    const uint32_t table_bytes = XTR_TRACK_SOUND_RECORDS * XTR_TRACK_SOUND_RECORD_BYTES;
    set32(d + SFX_RECORD_BYTES, table_bytes);
    uint8_t *entries = new_buffer(decode, SFX_RECORDS, table_bytes);
    if (!entries)
        return XTR_COURSE_BAD_DATA; // The original sound loader returns error 3 on allocation failure.
    memset(entries, 0, table_bytes);
    for (unsigned slot = 1; slot < XTR_TRACK_SOUND_RECORDS; ++slot)
        if (read_bytes(&stream, entries + slot * XTR_TRACK_SOUND_RECORD_BYTES + 4, 6) != XTR_TRACK_DECODED)
            return XTR_COURSE_BAD_DATA;
    chunk = take(&stream, 8);
    if (!chunk || memcmp(chunk, "BODY", 4))
        return XTR_COURSE_BAD_DATA;
    const uint32_t bytes = be32(chunk + 4);
    if (!bytes || bytes > UINT32_MAX - 2 || bytes > stream.size - stream.offset)
        return XTR_COURSE_BAD_DATA;
    set32(d + SFX_BODY_BYTES, bytes + 2);
    const uint32_t samples = allocate_samples(decode->context, bytes + 2);
    set32(d + SFX_BODY, samples);
    if (!samples)
        return XTR_COURSE_BAD_DATA;
    uint8_t *body = decode->memory(decode->context, samples, bytes + 2);
    memcpy(body, take(&stream, bytes), bytes);

    /* $9fcce2, with playback flags from the original $9fcd2a table.
     * Addresses advance in bytes while each player record stores words. */
    static const uint8_t flags[XTR_TRACK_SOUND_RECORDS] = {
        0, 0x91, 0x21, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
        9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    };
    uint32_t offset = 0;
    for (unsigned slot = 0; slot < XTR_TRACK_SOUND_RECORDS; ++slot) {
        uint8_t *entry = entries + slot * XTR_TRACK_SOUND_RECORD_BYTES;
        const uint32_t length = be16(entry + 4);
        if (length > bytes - offset)
            return XTR_COURSE_BAD_DATA;
        if (length) {
            set32(entry, samples + offset);
            set16(body + offset, 0);
            set16(entry + 4, (uint16_t)((length + 1) / 2));
            entry[10] = flags[slot];
        } else {
            set32(entry, samples + bytes);
            set16(entry + 4, 1);
        }
        offset += length;
    }
    return XTR_COURSE_OK;
}

bool xtr_resolve_track_objects(XtrTrackDecode *decode)
{
    /* $9fcd78: placed objects refer to prototypes, and prototypes have
     * separate shape and variant lists. Zero is an absent reference. */
    uint8_t *d = decode->descriptor;
    const uint32_t prototype_base = be32(d + PROTOTYPES);
    const unsigned object_count = be16(d + OBJECT_COUNT), prototype_count = be16(d + PROTOTYPE_COUNT);
    if (prototype_count > PROTOTYPE_SLOTS)
        return false;
    if (object_count) {
        uint8_t *objects = decode->memory(decode->context, be32(d + OBJECTS), object_count * 16u + 4u);
        for (unsigned i = 0; i < object_count; ++i) {
            uint8_t *reference = objects + 16u * i + 8u;
            const uint32_t number = be32(reference);
            if (number > PROTOTYPE_SLOTS)
                return false;
            if (number)
                set32(reference, prototype_base + PROTOTYPE_BYTES * (number - 1u));
        }
    }
    if (!prototype_count)
        return true;
    uint8_t *prototypes = decode->memory(decode->context, prototype_base, PROTOTYPE_BYTES * PROTOTYPE_SLOTS);
    for (unsigned i = 0; i < prototype_count; ++i) {
        uint8_t *prototype = prototypes + PROTOTYPE_BYTES * i;
        const uint32_t shape = be32(prototype + 0x1a), variant = be32(prototype + 0x1e);
        if (shape > PROTOTYPE_SLOTS || variant > PROTOTYPE_SLOTS)
            return false;
        if (shape)
            set32(prototype + 0x1a, be32(d + SHAPES + (shape - 1u) * 4u));
        if (variant)
            set32(prototype + 0x1e, be32(d + VARIANTS + (variant - 1u) * 4u));
    }
    unsigned animations = 0;
    for (unsigned i = 0; i < prototype_count; ++i) {
        const uint32_t shape = be32(d + SHAPES + i * 4u);
        if (shape && be16(decode->memory(decode->context, shape, 2)) > 1)
            set32(d + ANIMATED_SHAPES + animations++ * 4u, shape);
    }
    return true;
}

static int32_t signed_word(uint16_t word)
{
    return word & 0x8000u ? (int32_t)word - 65536 : word;
}

static int32_t sign(int32_t value)
{
    return (value > 0) - (value < 0);
}

static bool index_wall(uint8_t *grid, uint8_t wall, const uint8_t *endpoints)
{
    /* $9fd066: signed word endpoints, with the course's 1024-unit Z
     * margin removed. Rasterize units, adding a wall once on cell entry.
     * The original walks up to but not including the second endpoint. */
    int32_t x = signed_word(be16(endpoints));
    int32_t z = signed_word((uint16_t)(be16(endpoints + 2) - 1024u));
    const int32_t dx = signed_word(be16(endpoints + 4)) - x;
    const int32_t dz = signed_word((uint16_t)(be16(endpoints + 6) - 1024u)) - z;
    const int32_t step_x = sign(dx), step_z = sign(dz);
    const int32_t span_x = dx ? dx * step_x : 1, span_z = dz ? dz * step_z : 1;
    const bool z_major = span_z > span_x;
    const int32_t major = z_major ? span_z : span_x, minor = z_major ? span_x : span_z;
    int32_t error = 2 * minor - major;
    int32_t last_x = -1, last_z = -1;
    for (int32_t step = 0; step < major; ++step) {
        const int32_t cell_x = x / 256, cell_z = z / 256;
        if (cell_x != last_x || cell_z != last_z) {
            const int32_t cell = cell_z * 32 + cell_x;
            if (cell < 0 || cell >= XTR_TRACK_WALL_GRID_BYTES / 16)
                return false;
            uint8_t *slots = grid + 16 * cell;
            for (unsigned slot = 0; slot < 16; ++slot) {
                if (slots[slot] != 0xff)
                    continue;
                slots[slot] = wall;
                break;
            }
            last_x = cell_x;
            last_z = cell_z;
        }
        while (error >= 0) {
            if (z_major) x += step_x;
            else z += step_z;
            error -= 2 * major;
        }
        if (z_major) z += step_z;
        else x += step_x;
        error += 2 * minor;
    }
    return true;
}

XtrTrackDecodeResult xtr_index_track_walls(XtrTrackDecode *decode)
{
    /* $9fcfce: 32 columns, sixteen byte-sized slots per cell. 0xff
     * means empty, and a full cell retains the first sixteen entries. */
    uint8_t *grid = new_buffer(decode, WALL_LOOKUP, XTR_TRACK_WALL_GRID_BYTES);
    if (!grid)
        return XTR_TRACK_ALLOCATION_FAILED;
    memset(grid, 0xff, XTR_TRACK_WALL_GRID_BYTES);
    const uint8_t *d = decode->descriptor;
    const uint32_t count = be32(d + WALL_COUNT);
    if (!count)
        return XTR_TRACK_DECODED;
    if (count > UINT16_MAX)
        return XTR_TRACK_SHORT_READ;
    const uint8_t *walls = decode->memory(decode->context, be32(d + WALLS), count * 16u);
    for (uint32_t index = 0; index < count; ++index)
        if (!index_wall(grid, (uint8_t)index, walls + index * 16u))
            return XTR_TRACK_SHORT_READ;
    return XTR_TRACK_DECODED;
}

XtrTrackDecodeResult xtr_load_track_tiles(XtrTrackDecode *decode)
{
    /* $9fc7d6/$9fd27c: the CD edition supplies every course bank as
     * preconverted .Chk bytes. No ILBM or planar conversion is needed. */
    enum { bank_count = 7, name_bytes = 32, bank_tiles = 5, tile_bytes = 0x1000 };
    uint8_t *d = decode->descriptor;
    for (unsigned slot = 0; slot < bank_count; ++slot) {
        const uint8_t *name = decode->tile_names + slot * name_bytes;
        if (!*name)
            continue;
        const uint8_t *end = memchr(name, 0, name_bytes);
        if (!end || end - name < 3)
            return XTR_TRACK_NAMED_FAILED;
        char path[sizeof "Tiles/" + name_bytes] = "Tiles/";
        const size_t stem = (size_t)(end - name) - 3;
        memcpy(path + 6, name, stem);
        memcpy(path + 6 + stem, "Chk", 4);
        uint8_t *bank = new_buffer(decode, TILE_BANKS + slot * 4u, XTR_TRACK_TILE_BANK_BYTES);
        if (!bank)
            return XTR_TRACK_ALLOCATION_FAILED;
        XtrTrackAsset asset;
        if (!decode->read_asset(decode->context, path, &asset) || asset.size != XTR_TRACK_TILE_BANK_BYTES)
            return XTR_TRACK_NAMED_FAILED;
        memcpy(bank, asset.bytes, XTR_TRACK_TILE_BANK_BYTES);
    }
    uint8_t *lookup = new_buffer(decode, TILE_LOOKUP, XTR_TRACK_TILE_LOOKUP_BYTES);
    if (!lookup)
        return XTR_TRACK_ALLOCATION_FAILED;
    /* $9fce5e: five banks start at tile ID zero and the last two
     * start at 128. A tile has four entries for the original byte lanes. */
    memset(lookup, 0, XTR_TRACK_TILE_LOOKUP_BYTES);
    for (unsigned slot = 0; slot < bank_count; ++slot) {
        const unsigned first = slot < 5 ? slot * 20u : 128u + (slot - 5u) * 20u;
        const uint32_t bank = be32(d + TILE_BANKS + slot * 4u);
        for (unsigned tile = 0; tile < bank_tiles; ++tile)
            for (unsigned lane = 0; lane < 4; ++lane)
                set32(lookup + 4u * (first + tile * 4u + lane), bank + tile * tile_bytes * 4u + lane);
    }
    /* $9fcf88: relocate both padding strips as well as the actual course. */
    const uint32_t bytes = XTR_TRACK_TILE_COUNT * 4u + decode->tile_margin_bytes;
    uint8_t *map = decode->memory(decode->context, be32(d + TILE_MAP) - decode->tile_margin_bytes / 2u, bytes);
    for (uint32_t offset = 0; offset < bytes; offset += 4u) {
        const uint32_t tile = be32(map + offset);
        if (tile >= XTR_TRACK_TILE_LOOKUP_BYTES / 4u)
            return XTR_TRACK_SHORT_READ;
        set32(map + offset, be32(lookup + tile * 4u));
    }
    const uint32_t tile = be32(d + DEFAULT_TILE);
    if (tile >= XTR_TRACK_TILE_LOOKUP_BYTES / 4u)
        return XTR_TRACK_SHORT_READ;
    set32(d + DEFAULT_TILE, be32(lookup + tile * 4u));
    return XTR_TRACK_DECODED;
}

void xtr_release_track_chunks(uint8_t *d, uint32_t tile_margin_bytes,
                              void (*release)(void *, uint32_t, uint32_t), void *context)
{
#define DROP(field, bytes, inset) do {                         \
        uint8_t *p = d + (field);                             \
        const uint32_t address = be32(p);                     \
        if (address) {                                        \
            release(context, address - (inset), (bytes));      \
            set32(p, 0);                                      \
        }                                                     \
    } while (0)
    /* $9fbb36 releases sound data first, then the display tables, course
     * objects and terrain. BODY records include two bytes of extra storage. */
    DROP(SFX_RECORDS, be32(d + SFX_RECORD_BYTES), 0);
    DROP(SFX_BODY, be32(d + SFX_BODY_BYTES) - 2u, 0);
    DROP(CAMERAS, (uint32_t)be16(d + CAMERA_COUNT) * 4u, 0);
    DROP(TILE_LOOKUP, XTR_TRACK_TILE_LOOKUP_BYTES, 0);
    DROP(BACKGROUND_COLUMNS, be32(d + BACKGROUND_BYTES), 0);
    DROP(BACKGROUND, be32(d + BACKGROUND_BYTES), 0);
    for (unsigned slot = 0; slot < 7; ++slot)
        DROP(TILE_BANKS + slot * 4u, XTR_TRACK_TILE_BANK_BYTES, 0);
    for (unsigned slot = 0; slot < be16(d + PALETTE_RANGE_COUNT); ++slot)
        DROP(PALETTE_RANGES + slot * 4u, be32(d + PALETTE_RANGE_SIZES + slot * 4u), 0);
    DROP(GROUND, 1024u, 0);
    DROP(HORIZON, 1024u, 0);
    DROP(PALETTE, 1024u, 0);
    for (unsigned slot = 0; slot < 6 && be32(d + VARIANTS + slot * 4u); ++slot)
        DROP(VARIANTS + slot * 4u, be32(d + VARIANT_SIZES + slot * 4u), 0);
    for (unsigned slot = 0; slot < 6 && be32(d + SHAPES + slot * 4u); ++slot)
        DROP(SHAPES + slot * 4u, be32(d + SHAPE_SIZES + slot * 4u), 0);
    DROP(PROTOTYPES, PROTOTYPE_BYTES * PROTOTYPE_SLOTS, 0);
    DROP(OBJECTS, (uint32_t)be16(d + OBJECT_COUNT) * 16u + 4u, 0);
    DROP(ROUTE, (uint32_t)be16(d + ROUTE_COUNT) * 16u, 0);
    const uint32_t path_count = be16(d + PATH_COUNT);
    DROP(WEAPONS, path_count * 4u, 0);
    DROP(JUMPS, path_count * 4u, 0);
    DROP(PATH, path_count * 16u, 0);
    DROP(ANIMATIONS, be32(d + ANIMATION_BYTES), 0);
    DROP(SURFACE_MAP, XTR_TRACK_SURFACE_BYTES, 0);
    DROP(WALLS, be32(d + WALL_COUNT) * 16u, 0);
    DROP(WALL_LOOKUP, XTR_TRACK_WALL_GRID_BYTES, 0);
    DROP(TILE_MAP, XTR_TRACK_TILE_COUNT * 4u + tile_margin_bytes, tile_margin_bytes / 2u);
#undef DROP
}
