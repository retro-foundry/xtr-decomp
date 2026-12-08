#include "race_checkpoints.h"

#include <stdio.h>
#include <stdlib.h>

static void expect(bool passed, const char *case_name)
{
    if (!passed) {
        fprintf(stderr, "checkpoint %s differs\n", case_name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    const XtrCheckpointGate east = {{100, 200}, {100, 220}, {100, 190}, 0xffffu};
    const XtrCheckpointGate west = {{100, 200}, {100, 190}, {100, 220}, 0};
    const XtrCheckpointGate south = {{100, 200}, {80, 200}, {120, 200}, 1};
    const XtrCheckpointGate north = {{100, 200}, {120, 200}, {80, 200}, 2};
    expect(xtr_passes_checkpoint(east, (XtrCoursePoint){100, 220}, false) &&
           !xtr_passes_checkpoint(east, (XtrCoursePoint){100, 221}, false) &&
           xtr_passes_checkpoint(east, (XtrCoursePoint){99, 190}, true), "increasing X");
    expect(xtr_passes_checkpoint(west, (XtrCoursePoint){99, 220}, false) &&
           !xtr_passes_checkpoint(west, (XtrCoursePoint){100, 220}, false) &&
           xtr_passes_checkpoint(west, (XtrCoursePoint){100, 190}, true), "decreasing X");
    expect(xtr_passes_checkpoint(south, (XtrCoursePoint){120, 200}, false) &&
           xtr_passes_checkpoint(south, (XtrCoursePoint){80, 199}, true) &&
           !xtr_passes_checkpoint(south, (XtrCoursePoint){121, 200}, false), "increasing Z");
    expect(xtr_passes_checkpoint(north, (XtrCoursePoint){80, 199}, false) &&
           xtr_passes_checkpoint(north, (XtrCoursePoint){120, 200}, true) &&
           !xtr_passes_checkpoint(north, (XtrCoursePoint){79, 199}, false), "decreasing Z");

    const XtrCheckpointStep run = xtr_next_checkpoint(4, 6, false);
    const XtrCheckpointStep lap = xtr_next_checkpoint(5, 6, false);
    const XtrCheckpointStep undo = xtr_next_checkpoint(5, 6, true);
    expect(run.checkpoint == 5 && !run.lap && lap.checkpoint == 0 && lap.lap &&
           undo.checkpoint == 0 && undo.clear_reverse && !undo.lap &&
           xtr_previous_checkpoint(0, 6) == 5 && xtr_previous_checkpoint(4, 6) == 3, "track wrap");

    const XtrLapStep finish = xtr_advance_lap(5, 5, false, true);
    const XtrLapStep ai_extra = xtr_advance_lap(7, 5, false, false);
    expect(finish.finish == XTR_HUMAN_FINISH && finish.lap == 6 &&
           ai_extra.finish == XTR_OPPONENT_FINISH && ai_extra.lap == 6 &&
           xtr_advance_lap(5, 5, true, true).finish == XTR_LAP_CONTINUES, "finish threshold");
    expect(xtr_finish_cue(1, false).style == 2 && xtr_finish_cue(3, true).icon == 2 &&
           xtr_finish_cue(4, true).icon == 4 && xtr_finish_cue(2, false).icon == 3,
           "finish notifications");

    const XtrCoursePoint target = {100, 100}, car = {103, 104};
    const XtrCarProgress normal = xtr_car_progress(target, car, 4, 6, 3, 1, false, false);
    const XtrCarProgress reverse = xtr_car_progress(target, car, 4, 6, 3, 2, false, true);
    const XtrCarProgress finished = xtr_car_progress(target, car, 4, 6, 6, 2, true, true);
    expect(normal.word == 0x0304 && normal.distance == 25 &&
           reverse.word == 0x0300 && reverse.distance == 0x20000 &&
           finished.word == 0x0613 && finished.distance == 25 && xtr_arena_progress((uint16_t)-9) == 991,
           "packed progress and distance");
    return EXIT_SUCCESS;
}
