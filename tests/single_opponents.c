#include "single_opponents.h"

#include <stdlib.h>

int main(void)
{
    const XtrCupSchedule schedule[XTR_SCHEDULE_CUPS] = {
        {.count = 2, .course = {{"Grasslands_1"}, {"Ace_Duplo_1"}}},
        {.count = 1, .course = {{"Ace_Duplo_1"}}},
        [11] = {.count = 1, .course = {{"Floating_City_2"}}},
    };
    const XtrCourseName duplo = {"ace_duplo_1"};
    const XtrCourseName partial = {"Ace_Duplo_10"};
    const XtrCourseName floating = {"FLOATING_CITY_2"};
    const XtrSingleOpponentSet first = xtr_single_opponent_set(&duplo, schedule, false);
    const XtrSingleOpponentSet last = xtr_single_opponent_set(&floating, schedule, false);
    if (!first.from_cup || first.cup || first.round != 1 ||
        !last.from_cup || last.cup != 11 || last.round ||
        xtr_single_opponent_set(&duplo, schedule, true).from_cup ||
        xtr_single_opponent_set(&partial, schedule, false).from_cup ||
        xtr_single_default_variant_offset(2, 7) != 23)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
