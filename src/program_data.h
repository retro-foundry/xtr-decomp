#ifndef XTR_PROGRAM_DATA_H
#define XTR_PROGRAM_DATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { XTR_HUNK_LIMIT = 32 };

typedef struct {
    uint32_t start, size;
    size_t offset;
} XtrProgramHunk;

/* Non-owning index of a parsed XTRP v1 image. The source bytes must
 * remain valid for subsequent installations. */
typedef struct {
    const uint8_t *bytes;
    uint32_t entry, count;
    XtrProgramHunk hunks[XTR_HUNK_LIMIT];
} XtrProgramData;

typedef struct { uint32_t base, size; } XtrProgramPool;

typedef enum {
    XTR_PROGRAM_OK, XTR_PROGRAM_HEADER, XTR_PROGRAM_COUNT,
    XTR_PROGRAM_TRUNCATED, XTR_PROGRAM_SPAN, XTR_PROGRAM_OVERLAP,
    XTR_PROGRAM_ENTRY, XTR_PROGRAM_LINK, XTR_PROGRAM_OUTSIDE_POOL,
    XTR_PROGRAM_UNMAPPED, XTR_PROGRAM_INSTALL_FAILED,
} XtrProgramStatus;

typedef struct {
    void *context;
    bool (*contains)(void *context, uint32_t start, uint32_t size);
    bool (*copy)(void *context, uint32_t start, const uint8_t *bytes, uint32_t size);
} XtrProgramTarget;

XtrProgramStatus xtr_program_parse(XtrProgramData *out, const uint8_t *bytes, size_t length);
XtrProgramStatus xtr_program_check_pools(const XtrProgramData *image, const XtrProgramPool *pools, size_t count);
XtrProgramStatus xtr_program_install(const XtrProgramData *image, XtrProgramTarget target);
const char *xtr_program_error(XtrProgramStatus status);

#ifdef __cplusplus
}
#endif
#endif
