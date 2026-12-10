#ifndef XTR_TRACK_CHUNKS_H
#define XTR_TRACK_CHUNKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_COURSE_VARIANTS = 0xe2, XTR_COURSE_VARIANT_SIZES = 0x1b2, XTR_COURSE_OBJECT_SLOTS = 6,
};

enum {
    XTR_TRACK_DESCRIPTOR_BYTES = 0x1d2,
    XTR_TRACK_HEADER_BYTES = 0x112,
    XTR_TRACK_TILE_COLUMNS = 128, XTR_TRACK_TILE_ROWS = 96,
    XTR_TRACK_TILE_WORLD_UNITS = 64,
    /* Conservative bound on forward depth across the map, including room
       for cameras outside the authored rectangle. */
    XTR_TRACK_FAR_DEPTH = (XTR_TRACK_TILE_COLUMNS + XTR_TRACK_TILE_ROWS) * XTR_TRACK_TILE_WORLD_UNITS,
    XTR_TRACK_TILE_COUNT = XTR_TRACK_TILE_COLUMNS * XTR_TRACK_TILE_ROWS,
    XTR_TRACK_SURFACE_BYTES = 0x20000,
    XTR_TRACK_WALL_GRID_BYTES = 0x2000,
    XTR_TRACK_TILE_BANK_BYTES = 0x14000,
    XTR_TRACK_TILE_LOOKUP_BYTES = 0x400,
    XTR_TRACK_TILES_NAME_BYTES = 7 * 32,
    XTR_TRACK_SOUND_NAME_BYTES = 32,
    XTR_TRACK_SOUND_RECORDS = 30,
    XTR_TRACK_SOUND_RECORD_BYTES = 12
};

typedef struct {
    const uint8_t *bytes;
    size_t size, offset;
} XtrTrackStream;

typedef struct {
    const uint8_t *bytes;
    size_t size;
} XtrTrackAsset;

typedef struct {
    void *context;
    uint32_t (*allocate)(void *context, uint32_t bytes);
    uint8_t *(*memory)(void *context, uint32_t address, uint32_t size);
    /* The returned bytes remain valid until the next asset request. */
    bool (*read_asset)(void *context, const char *relative_path, XtrTrackAsset *asset);
    uint8_t *descriptor;
    uint8_t *header;
    uint8_t *tile_names;
    uint8_t *sound_name;
    uint32_t tile_margin_bytes;
} XtrTrackDecode;

typedef enum {
    XTR_TRACK_DECODED, XTR_TRACK_SHORT_READ, XTR_TRACK_ALLOCATION_FAILED, XTR_TRACK_NAMED_FAILED,
    XTR_TRACK_NO_BACKGROUND
} XtrTrackDecodeResult;

/* Error values consumed by the original FrontEnd's course service. */
typedef enum {
    XTR_COURSE_OK = 0, XTR_COURSE_MISSING = 1, XTR_COURSE_RESOURCE_MISSING = 2,
    XTR_COURSE_BAD_DATA = 3, XTR_COURSE_NO_MEMORY = 4, XTR_COURSE_WRONG_FORMAT = 5
} XtrCourseError;

XtrCourseError xtr_load_track_file(XtrTrackDecode *decode, XtrTrackAsset file);
void xtr_register_track_session(uint8_t session[12], uint32_t settings, uint32_t retry, uint32_t settled);
XtrCourseError xtr_load_track_sound(XtrTrackDecode *decode, XtrTrackAsset file,
                                  uint32_t (*allocate_samples)(void *, uint32_t));

/* Input starts at the first chunk after FORM/XTRK. The original loader
 * keeps reading to physical EOF, even past the FORM's stated length. */
XtrTrackDecodeResult xtr_decode_track_chunks(XtrTrackDecode *decode, XtrTrackStream *stream);

/* Resolve one-based identifiers and collect multi-frame shapes after decode. */
bool xtr_resolve_track_objects(XtrTrackDecode *decode);

/* Build the ordered index of walls visible to each collision cell. */
XtrTrackDecodeResult xtr_index_track_walls(XtrTrackDecode *decode);

/* Load the original CD edition's chunky tile banks and relocate the map. */
XtrTrackDecodeResult xtr_load_track_tiles(XtrTrackDecode *decode);

/* Release the descriptor's contents in original order. The caller owns the
 * descriptor itself and its registration with the course service. */
void xtr_release_track_chunks(uint8_t *descriptor, uint32_t tile_margin_bytes,
                              void (*release)(void *, uint32_t, uint32_t), void *context);

#ifdef __cplusplus
}
#endif

#endif
