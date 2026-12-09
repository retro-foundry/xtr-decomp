#include "menu_race.h"
#include "menu_driver.h"

static uint16_t read_word(XtrMenuMemory m, uint32_t address)
{
    const uint8_t *p = m.span(m.context, address, 2);
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

uint16_t xtr_limit_single_opponents(XtrMenuMemory m, uint16_t *capacity)
{
    const uint32_t count_address = 0x876a7c;
    const uint16_t slots = (uint16_t)(XTR_DRIVER_COUNT - read_word(m, XTR_DRIVER_SETTINGS + 0xa) -
                                     read_word(m, XTR_DRIVER_SETTINGS + 0xc));
    const uint16_t previous = read_word(m, count_address);
    const uint16_t count = (previous ^ 0x8000u) > (slots ^ 0x8000u) ? slots : previous;
    uint8_t *p = m.span(m.context, count_address, 2);
    p[0] = (uint8_t)(count >> 8);
    p[1] = (uint8_t)count;
    *capacity = slots;
    return count;
}

bool xtr_menu_prepare_race(XtrMenuRaceService service, void *context)
{
    if (!service(context, XTR_MENU_REGISTER_COURSE))
        return false;
    service(context, XTR_MENU_LOAD_RACE_MODULE);
    service(context, XTR_MENU_RELEASE_DISPLAY);
    service(context, XTR_MENU_MARK_RACE_PENDING);
    return true;
}

XtrMenuRaceExit xtr_menu_restore_after_race(XtrMenuRaceService service, void *context)
{
    service(context, XTR_MENU_RESET_RACE_INPUT);
    service(context, XTR_MENU_RELEASE_COURSE);
    if (!service(context, XTR_MENU_ALLOCATE_DISPLAY))
        return XTR_MENU_RACE_NO_DISPLAY;
    service(context, XTR_MENU_RESTORE_DISPLAY);
    if (!service(context, XTR_MENU_RACE_REPORTED_ERROR))
        return XTR_MENU_RACE_RETURNED;
    service(context, XTR_MENU_NOTIFY_LINK_ERROR);
    return XTR_MENU_RACE_ERROR_NOTICE;
}
