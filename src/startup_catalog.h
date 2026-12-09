#ifndef XTR_STARTUP_CATALOG_H
#define XTR_STARTUP_CATALOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Packed catalogue retained while translated FrontEnd and Race callers use it. */
enum {
    XTR_CATALOG_BASE = 0x87c858, XTR_CATALOG_BYTES = 0x79b4,
    XTR_CATALOG_SEASONS = 0x160, XTR_CATALOG_SEASON_BYTES = 0x4ba,
    XTR_CATALOG_CUPS = 0x1dbc, XTR_CATALOG_CUP_BYTES = 0x2f2,
    XTR_CATALOG_CAR_TYPES = 0x6624, XTR_CATALOG_CAR_BYTES = 44,
    XTR_CATALOG_MODULES = 0x7594, XTR_CATALOG_SOUND_SETS = 0x77b4,
    XTR_CATALOG_MODULE_COUNT = 0x58, XTR_CATALOG_MODULE_BYTES = 34, XTR_MODULE_NAME_BYTES = 32,
    XTR_CATALOG_SOUND_COUNT = 0x5a,
};

typedef struct {
    const uint8_t *data;
    size_t size;
} XtrCatalogText;

bool xtr_catalog_season(uint8_t table[XTR_CATALOG_BYTES], XtrCatalogText source);
bool xtr_catalog_cars(uint8_t table[XTR_CATALOG_BYTES], XtrCatalogText source);
void xtr_catalog_modules(uint8_t table[XTR_CATALOG_BYTES], XtrCatalogText source);

#ifdef __cplusplus
}
#endif
#endif
