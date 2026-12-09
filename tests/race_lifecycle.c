#include "race_lifecycle.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    char trace[12];
    unsigned count;
    uint32_t address, bytes;
    bool course_valid;
} Test;

static Test *record(void *context, char step)
{
    Test *t = context;
    t->trace[t->count++] = step;
    return t;
}

static bool prepare(void *context) { return record(context, 'P')->course_valid; }
static void enter(void *context) { record(context, 'D'); }
static void arm(void *context) { record(context, 'A'); }
static void stop(void *context) { record(context, 'S'); }
static void release(void *context) { record(context, 'F'); }
static void drain(void *context) { record(context, 'H'); }
static void leave(void *context) { record(context, 'E'); }

static uint32_t reserve(void *context, uint32_t bytes)
{
    Test *t = record(context, 'W');
    t->bytes = bytes;
    return t->address;
}

int main(void)
{
    Test t = {.course_valid = true, .address = 0x1e83e8};
    const XtrRaceLifecycle race = {&t, prepare, enter, reserve, arm, stop, release, drain, leave};
    if (!xtr_race_enter(&race) || strcmp(t.trace, "PDWA") || t.bytes != 100)
        return EXIT_FAILURE;
    xtr_race_leave(&race);
    if (strcmp(t.trace, "PDWASFHE"))
        return EXIT_FAILURE;
    t = (Test){0};
    if (xtr_race_enter(&race) || strcmp(t.trace, "P"))
        return EXIT_FAILURE;
    t = (Test){.course_valid = true, .address = 0x1e0000};
    if (xtr_race_enter(&race) || strcmp(t.trace, "PDWSFHE"))
        return EXIT_FAILURE;

    uint32_t addresses[XTR_RACE_LEGACY_PLANES];
    xtr_race_legacy_plane_addresses(0xffffff00, addresses);
    static const uint32_t expected[] = {0xffffff00, 0x540, 0xb80, 0x11c0, 0x1800, 0x1e40};
    return memcmp(addresses, expected, sizeof addresses) ? EXIT_FAILURE : EXIT_SUCCESS;
}
