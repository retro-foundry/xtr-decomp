#include "race_course.h"
#include "menu_ram.h"
#include "race_session.h"

XtrFrontServiceFault xtr_race_prepare_course(XtrCallbackState *f, XtrLiveCourse course, XtrEffectMemory effects,
                                           void (*call)(void *, uint32_t), bool *loaded)
{
    const XtrMenuMemory m = course.memory;
    /* The cold image's device probe reads a stable native layout mirror. */
    xtr_menu_write8(m, 0x8dd1e6, (uint8_t)xtr_menu_read16(m, f->a[6] + 0x7c));
    xtr_race_clear_keys(f, effects);
    f->a[1] = 0x8e1f76;
    f->d[0] = 0;
    call(m.context, XTR_FRONT_OPEN_LIBRARY);
    const uint32_t library = f->a[6] = f->d[0];
    xtr_menu_write32(m, 0x8e1f72, library);
    const uint32_t settings = xtr_menu_read32(m, library + 0x364);
    xtr_menu_write32(m, 0x8e1f60, settings);
    const XtrFrontServiceFault fault = xtr_course_assets_relocate(course, library, loaded);
    if (fault.reason || fault.file != XTR_FILE_OK) return fault;
    f->d[0] = *loaded;
    if (!*loaded) {
        f->a[0] = settings;
        xtr_menu_write16(m, settings + 0x60, 4);
    }
    xtr_callback_test(f, 32, f->d[0]);
    return (XtrFrontServiceFault){0};
}
