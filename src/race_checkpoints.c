#include "race_checkpoints.h"

static int32_t signed_word(uint16_t value)
{
    return (value & 0x8000u) ? (int32_t)value - 65536 : value;
}

static bool along_segment(uint16_t point, uint16_t low, uint16_t high)
{
    return signed_word(low) <= signed_word(point) && signed_word(point) <= signed_word(high);
}

bool xtr_passes_checkpoint(XtrCheckpointGate gate, XtrCoursePoint car, bool backward)
{
    /* The 68000 branch on the across-gate subtraction reads the sign
     * bit of the word result. The along-gate comparisons are signed. */
    const bool x_before = ((uint16_t)(car.x - gate.anchor.x) & 0x8000u) != 0;
    const bool z_before = ((uint16_t)(car.z - gate.anchor.z) & 0x8000u) != 0;
    if (gate.direction & 0x8000u)
        return x_before == backward && along_segment(car.z, gate.end.z, gate.anchor.z);
    if (gate.direction == 0)
        return x_before != backward && along_segment(car.z, gate.anchor.z, gate.end.z);
    if (gate.direction == 1)
        return z_before == backward && along_segment(car.x, gate.anchor.x, gate.end.x);
    return z_before != backward && along_segment(car.x, gate.end.x, gate.anchor.x);
}

XtrCheckpointStep xtr_next_checkpoint(uint16_t current, uint16_t count, bool reversing)
{
    const uint16_t next = (uint16_t)((current & 0x7fffu) + 1u);
    if (next == count)
        return (XtrCheckpointStep){0, !reversing, reversing};
    return (XtrCheckpointStep){next, false, false};
}

uint16_t xtr_previous_checkpoint(uint16_t current, uint16_t count)
{
    const uint16_t previous = (uint16_t)(2u * current - 2u);
    return previous & 0x8000u ? (uint16_t)(2u * (count - 1u)) >> 1 : previous >> 1;
}

XtrLapStep xtr_advance_lap(uint16_t lap, uint16_t limit, bool alone, bool human)
{
    const uint16_t next = (uint16_t)(lap + 1u);
    if (alone || signed_word(next) <= signed_word(limit))
        return (XtrLapStep){next, XTR_LAP_CONTINUES};
    return human ? (XtrLapStep){next, XTR_HUMAN_FINISH} :
                   (XtrLapStep){(uint16_t)(limit + 1u), XTR_OPPONENT_FINISH};
}

XtrFinishCue xtr_finish_cue(uint16_t rank, bool awards_top_three)
{
    if (rank == 1)
        return (XtrFinishCue){0, 9, 2};
    if (awards_top_three)
        return (XtrFinishCue){signed_word(rank) <= 3 ? 2 : 4, 4, 1};
    return (XtrFinishCue){3, 4, 1};
}

XtrCarProgress xtr_car_progress(XtrCoursePoint next_gate, XtrCoursePoint car, uint16_t checkpoint,
                                uint16_t count, uint16_t lap, uint16_t rank, bool finished, bool reversing)
{
    const int32_t dx = signed_word((uint16_t)(next_gate.x - car.x));
    const int32_t dz = signed_word((uint16_t)(next_gate.z - car.z));
    uint32_t distance = (uint32_t)(dx * dx) + (uint32_t)(dz * dz);
    unsigned subrank = checkpoint;
    if (finished)
        subrank = 21u - rank;
    else if (reversing) {
        distance = (uint32_t)(uint16_t)(count - checkpoint) << 16;
        subrank = 0;
    }
    const uint16_t progress = (uint16_t)((uint32_t)lap << 8 | (subrank & 0xffu));
    return (XtrCarProgress){progress, distance};
}

uint16_t xtr_arena_progress(uint16_t score)
{
    return (uint16_t)(score + 1000u);
}
