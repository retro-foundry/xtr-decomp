#include "single_opponents.h"

static unsigned char ascii_upper(unsigned char c)
{
    return c >= 'a' && c <= 'z' ? (unsigned char)(c - ('a' - 'A')) : c;
}

static bool course_matches(const XtrCourseName *a, const XtrCourseName *b)
{
    for (unsigned i = 0; i < XTR_COURSE_NAME_BYTES; ++i) {
        const unsigned char c = ascii_upper((unsigned char)a->title[i]);
        if (c != ascii_upper((unsigned char)b->title[i]))
            return false;
        if (!c)
            return true;
    }
    return true;
}

XtrSingleOpponentSet xtr_single_opponent_set(const XtrCourseName *chosen,
                                            const XtrCupSchedule cups[XTR_SCHEDULE_CUPS], bool linked)
{
    /* Link games retain the default table. Local games use the first
     * case-insensitive match in cup and round order, if there is one. */
    if (!linked)
        for (uint16_t cup = 0; cup < XTR_SCHEDULE_CUPS; ++cup)
            for (uint16_t round = 0; round < cups[cup].count; ++round)
                if (course_matches(chosen, &cups[cup].course[round]))
                    return (XtrSingleOpponentSet){cup, round, true};
    return (XtrSingleOpponentSet){0, 0, false};
}

uint32_t xtr_single_default_variant_offset(uint16_t preset, uint16_t seat)
{
    return (uint32_t)preset * 8u + seat;
}
