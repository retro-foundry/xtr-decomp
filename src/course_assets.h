#ifndef XTR_COURSE_ASSETS_H
#define XTR_COURSE_ASSETS_H

#include "frontend_services.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    XtrMenuMemory memory;
    XtrFrontServices *services;
} XtrLiveCourse;

XtrFrontServiceFault xtr_course_assets_step(XtrLiveCourse, XtrCallbackState *);
XtrFrontServiceFault xtr_course_assets_relocate(XtrLiveCourse, uint32_t library, bool *loaded);

#ifdef __cplusplus
}
#endif
#endif
