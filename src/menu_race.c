#include "menu_race.h"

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
