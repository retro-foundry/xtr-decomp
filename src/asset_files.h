#ifndef XTR_ASSET_FILES_H
#define XTR_ASSET_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Roots are UTF-8 host paths. Requests are slash-separated asset names. */
typedef struct { const char *assets, *packed, *save; } XtrAssetRoots;
typedef struct { uint8_t *bytes; size_t size; } XtrAssetFile;
typedef enum {
    XTR_FILE_OK, XTR_FILE_ABSENT, XTR_FILE_INVALID_PATH, XTR_FILE_BAD_SIZE,
    XTR_FILE_IO, XTR_FILE_NO_MEMORY, XTR_FILE_COMPRESSED, XTR_FILE_PACKED_BACKDROP_MISSING,
    XTR_FILE_CALLBACK_FAILED,
} XtrFileStatus;
typedef enum { XTR_FILE_ASSET, XTR_FILE_LEGACY_RAW, XTR_FILE_LEGACY_PACKED } XtrFileRequest;

XtrFileStatus xtr_asset_file_read(const XtrAssetRoots *roots, const char *name, XtrFileRequest request,
                                  XtrAssetFile *file);
void xtr_asset_file_destroy(XtrAssetFile *file);
/* Raw staged data, with neither save overrides nor compressed-file detection. */
XtrFileStatus xtr_asset_read_exact(const char *root, const char *name, bool fold_names, uint8_t *bytes, size_t size);
/* Explicit UTF-8 host path. Only regular files are loaded and the limit
 * is checked before allocation. No resource lookup or save override. */
XtrFileStatus xtr_file_read_bounded(const char *path, size_t limit, XtrAssetFile *file);
XtrFileStatus xtr_asset_read_setting(const XtrAssetRoots *roots, const char *name, uint8_t *bytes, size_t size);
XtrFileStatus xtr_asset_write_setting(const XtrAssetRoots *roots, const char *name,
                                      const uint8_t *bytes, size_t size);

typedef bool (*XtrAssetVisit)(void *context, const char *filename);
XtrFileStatus xtr_asset_visit_files(const XtrAssetRoots *roots, const char *directory,
                                    XtrAssetVisit visit, void *context);

#ifdef __cplusplus
}
#endif
#endif
