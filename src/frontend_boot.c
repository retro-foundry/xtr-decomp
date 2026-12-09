#include "frontend_boot.h"
#include "frontend_field.h"
#include "front_assets.h"
#include "game_images.h"
#include "menu_callback.h"
#include "menu_flow.h"
#include "startup_catalog.h"

enum {
    MENU_STACK_TOP = 0x9f1e00, MENU_DISPLAY_BUFFER = 0x876408, SOUND_FILTER = 0x44,
    SOUNDS_LIMIT = 32, SERVICE_TOKEN = 0xdff000,
};

static XtrBootFault load_catalogue(XtrCallbackState *f, const XtrFrontendBoot *h)
{
    static const struct {
        const char *path, *reason;
        bool (*parse)(uint8_t *, XtrCatalogText);
    } files[] = {
        {"Misc/Season", "invalid XTR Cup and Season catalogue (Misc/Season)", xtr_catalog_season},
        {"Misc/CarTypes", "invalid XTR car presets (Misc/CarTypes)", xtr_catalog_cars},
        {"Misc/Modules", NULL, NULL},
    };
    const XtrMenuMemory m = h->memory;
    uint8_t *table = m.span(m.context, XTR_CATALOG_BASE, XTR_CATALOG_BYTES);
    for (size_t i = 0; i < sizeof files / sizeof *files; ++i) {
        XtrAssetFile bytes;
        const XtrFileStatus status = xtr_asset_file_read(&h->roots, files[i].path, XTR_FILE_ASSET, &bytes);
        if (status != XTR_FILE_OK)
            return (XtrBootFault){.address = f->pc, .file = status, .path = files[i].path};
        const XtrCatalogText text = {bytes.bytes, bytes.size};
        bool valid = true;
        if (files[i].parse) valid = files[i].parse(table, text);
        else xtr_catalog_modules(table, text);
        xtr_asset_file_destroy(&bytes);
        if (!valid) return (XtrBootFault){.reason = files[i].reason, .address = f->pc};
    }
    f->a[0] = XTR_CATALOG_BASE + XTR_CATALOG_SOUND_SETS;
    f->a[1] = XTR_CATALOG_BASE + SOUND_FILTER;
    f->d[0] = SOUNDS_LIMIT;
    h->call(m.context, XTR_FRONT_LIST_SOUNDS);
    xtr_menu_write16(m, XTR_CATALOG_BASE + XTR_CATALOG_SOUND_COUNT, (uint16_t)f->d[0]);
    return (XtrBootFault){0};
}

XtrBootFault xtr_frontend_boot(XtrCallbackState *f, const XtrFrontendBoot *h)
{
    const XtrMenuMemory m = h->memory;
    xtr_front_use_loader_data(m);
    xtr_callback_set_flags(f, 0);
    f->a[7] = MENU_STACK_TOP;
    f->pc = XTR_MENU_DISPATCH_ENTRY;
    xtr_menu_write32(m, 0x8785ec, MENU_STACK_TOP);
    xtr_menu_write32(m, 0x87b770, MENU_STACK_TOP);
    xtr_menu_write32(m, 0x8785d8, XTR_FRONT_EXEC_BASE);
    xtr_menu_write32(m, 0x8785d0, XTR_RACING_LIBRARY);
    xtr_menu_write8(m, 0x87645e, 0); /* The bundled game needs no removable-media requester. */
    if (!h->allocate_display(m.context))
        return (XtrBootFault){.reason = "not enough XTR FrontEnd compatibility memory", .address = MENU_DISPLAY_BUFFER};
    xtr_default_preferences(m, h->entropy, m.context);
    xtr_load_preferences(m, h->read_setting, h->entropy, m.context);
    const XtrBootFault catalogue = load_catalogue(f, h);
    if (catalogue.reason || catalogue.file != XTR_FILE_OK) return catalogue;
    if (!xtr_build_competition_menus(m))
        return (XtrBootFault){.reason = "XTR competition menu exceeds its catalogue", .address = XTR_CATALOG_BASE};
    xtr_install_menu_art_ids(m);
    xtr_clear_menu_input(m);
    xtr_request_first_title(m);
    f->a[6] = SERVICE_TOKEN;
    xtr_menu_push(f, m, XTR_FRONTEND_SHUTDOWN);
    return (XtrBootFault){0};
}
