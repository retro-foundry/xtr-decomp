#ifndef XTR_RACE_COURSE_H
#define XTR_RACE_COURSE_H

#include "course_assets.h"
#include "race_effects.h"

#ifdef __cplusplus
extern "C" {
#endif

XtrFrontServiceFault xtr_race_prepare_course(XtrCallbackState *, XtrLiveCourse, XtrEffectMemory,
                                           void (*call)(void *, uint32_t), bool *loaded);

#ifdef __cplusplus
}
#endif
#endif
