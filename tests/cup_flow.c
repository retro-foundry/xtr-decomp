#include "cup_flow.h"

#include <stdlib.h>

int main(void)
{
    if (xtr_cup_record_offset(2) != 0x5e4)
        return EXIT_FAILURE;
    XtrCupCursor c = {0x1000, 2, 0};
    if (!xtr_cup_advance(&c) || c.course != 0x1024 || c.remaining != 1 || c.round != 1 ||
        xtr_cup_advance(&c) || c.course != 0x1024 || c.remaining != 0 || c.round != 1)
        return EXIT_FAILURE;

    XtrCupScore roster[XTR_CUP_FIELD_SIZE] = {0};
    roster[0] = (XtrCupScore){true, false, true, 2, 20};
    if (xtr_cup_intro(0, 0, false, roster) != XTR_CUP_PREVIEW ||
        xtr_cup_intro(1, 1, false, roster) != XTR_CUP_SKIP_COURSE ||
        xtr_cup_intro(1, 1, true, roster) != XTR_CUP_BONUS_INTRO ||
        xtr_cup_intro(1, 0, true, roster) != XTR_CUP_SKIP_COURSE ||
        xtr_cup_intro(1, 0, false, roster) != XTR_CUP_SKIP_COURSE)
        return EXIT_FAILURE;
    roster[7].human = true;
    if (xtr_cup_intro(1, 1, false, roster) != XTR_CUP_BONUS_INTRO)
        return EXIT_FAILURE;
    if (xtr_cup_after_preview(true, false) != XTR_CUP_CANCEL ||
        xtr_cup_after_preview(false, false) != XTR_CUP_RESEED ||
        xtr_cup_after_preview(false, true) != XTR_CUP_START)
        return EXIT_FAILURE;

    bool humans[XTR_CUP_QUALIFYING_PLACES] = {false, false, true};
    if (xtr_cup_best_human(humans) != 2 || !xtr_cup_qualified(0, false, humans))
        return EXIT_FAILURE;
    humans[2] = false;
    if (xtr_cup_best_human(humans) != XTR_CUP_QUALIFYING_PLACES ||
        xtr_cup_qualified(0, false, humans) || !xtr_cup_qualified(0, true, humans) ||
        !xtr_cup_qualified(1, false, humans))
        return EXIT_FAILURE;

    XtrCupScore winner = {true, false, false, 0xffff, 0xffffffff};
    XtrCupScore dnf = {true, true, false, 5, 50};
    XtrCupScore opponent = {false, true, false, 9, 10};
    if (!xtr_cup_score(&winner, 0, 10, 200) || winner.has_lost ||
        winner.points != 9 || winner.rank_adjustment != 199 ||
        xtr_cup_score(&dnf, 7, 1, 200) || !dnf.has_lost ||
        dnf.points != 5 || dnf.rank_adjustment != 50 ||
        !xtr_cup_score(&opponent, 1, 6, 180) || !opponent.has_lost ||
        opponent.points != 15 || opponent.rank_adjustment != 190)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
