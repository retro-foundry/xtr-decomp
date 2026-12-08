#include "race_car_impulse.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { \
    if (!(test)) { fprintf(stderr, "line %d: %s\n", __LINE__, #test); return EXIT_FAILURE; } \
} while (0)

int main(void)
{
    const XtrImpactCar a = {2000, 690, 15}, b = {1000, 10, 1};
    CHECK(xtr_car_relative_heading(10, 690) == 40);
    CHECK(xtr_car_relative_heading(690, 10) == 680);

    XtrCarImpact impact = xtr_car_impact(a, b, 0);
    CHECK(impact.self.speed == 1000 && impact.other.speed == 500);
    CHECK(impact.self.residual == 640 && impact.self.residual_heading == 10);
    CHECK(impact.other.residual == 1000 && impact.other.residual_heading == 690);
    CHECK(impact.self.contact_counter == 13 && impact.other.contact_counter == UINT16_MAX);
    impact = xtr_car_impact(a, b, 16384);
    CHECK(impact.self.speed == 1000 && impact.other.speed == 2000);
    impact = xtr_car_impact(a, b, (uint16_t)-16384);
    CHECK(impact.self.speed == (uint16_t)-1000 && impact.other.speed == (uint16_t)-2000);

    const XtrImpactCar slow = {0, 10, 0}, reversing = {(uint16_t)-1001, 123, 0};
    impact = xtr_car_impact(slow, b, 0);
    CHECK(impact.other.residual == (uint16_t)-640 && impact.other.residual_heading == b.heading);
    impact = xtr_car_impact(a, reversing, 0);
    CHECK(impact.self.residual == (uint16_t)-640 && impact.self.residual_heading == reversing.heading);
    CHECK(impact.other.speed == (uint16_t)-501);
    impact = xtr_car_impact((XtrImpactCar){894, 22, 0}, b, 0);
    CHECK(impact.other.residual_heading == b.heading);
    impact = xtr_car_impact((XtrImpactCar){896, 22, 0}, b, 0);
    CHECK(impact.other.residual_heading == 22);

    const XtrRacePosition p = {0x100000, 0x100000};
    const XtrRacePosition close = {0x170000, 0x0f0000}, apart = {0x180000, 0x170000};
    CHECK(xtr_car_level_contact(p, close, UINT32_MAX, 0, 0).action == XTR_LEVEL_CLOSE_CRASH);
    XtrLevelContact plan = xtr_car_level_contact(p, apart, UINT32_MAX, 0, 0);
    CHECK(plan.separation == 0x80000 && plan.extend && plan.action == XTR_LEVEL_HOLD);
    CHECK(xtr_car_level_contact(p, apart, 0, 0, 0xfffbu).action == XTR_LEVEL_SPIN_SELF);
    CHECK(xtr_car_level_contact(p, apart, 0, 0xfffbu, 0).action == XTR_LEVEL_SPIN_OTHER);
    CHECK(xtr_car_level_contact(p, apart, 0, 0xfffbu, 0xfffbu).action == XTR_LEVEL_IMPACT);
    CHECK(xtr_car_spin_start(0) == 0xb400 && xtr_car_spin_start(479) == 0xefe0);
    return EXIT_SUCCESS;
}
