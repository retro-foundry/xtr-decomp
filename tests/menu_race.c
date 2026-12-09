#include "menu_race.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    bool course, display, race_error;
    XtrMenuRaceOperation calls[8];
    unsigned count;
} Fixture;

static bool service(void *context, XtrMenuRaceOperation operation)
{
    Fixture *fixture = context;
    if (fixture->count == 8)
        exit(EXIT_FAILURE);
    fixture->calls[fixture->count++] = operation;
    switch (operation) {
    case XTR_MENU_REGISTER_COURSE: return fixture->course;
    case XTR_MENU_ALLOCATE_DISPLAY: return fixture->display;
    case XTR_MENU_RACE_REPORTED_ERROR: return fixture->race_error;
    default: return true;
    }
}

int main(void)
{
    Fixture fixture = {0};
    if (xtr_menu_prepare_race(service, &fixture) || fixture.count != 1 ||
        fixture.calls[0] != XTR_MENU_REGISTER_COURSE)
        return EXIT_FAILURE;
    static const XtrMenuRaceOperation launch[] = {
        XTR_MENU_REGISTER_COURSE, XTR_MENU_LOAD_RACE_MODULE,
        XTR_MENU_RELEASE_DISPLAY, XTR_MENU_MARK_RACE_PENDING
    };
    fixture = (Fixture){.course = true};
    if (!xtr_menu_prepare_race(service, &fixture) || fixture.count != 4 ||
        memcmp(fixture.calls, launch, sizeof launch))
        return EXIT_FAILURE;

    static const XtrMenuRaceOperation restore[] = {
        XTR_MENU_RESET_RACE_INPUT, XTR_MENU_RELEASE_COURSE,
        XTR_MENU_ALLOCATE_DISPLAY, XTR_MENU_RESTORE_DISPLAY,
        XTR_MENU_RACE_REPORTED_ERROR, XTR_MENU_NOTIFY_LINK_ERROR
    };
    fixture = (Fixture){0};
    if (xtr_menu_restore_after_race(service, &fixture) != XTR_MENU_RACE_NO_DISPLAY ||
        fixture.count != 3 || memcmp(fixture.calls, restore, 3 * sizeof *restore))
        return EXIT_FAILURE;
    fixture = (Fixture){.display = true};
    if (xtr_menu_restore_after_race(service, &fixture) != XTR_MENU_RACE_RETURNED ||
        fixture.count != 5 || memcmp(fixture.calls, restore, 5 * sizeof *restore))
        return EXIT_FAILURE;
    fixture = (Fixture){.display = true, .race_error = true};
    if (xtr_menu_restore_after_race(service, &fixture) != XTR_MENU_RACE_ERROR_NOTICE ||
        fixture.count != 6 || memcmp(fixture.calls, restore, sizeof restore))
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
