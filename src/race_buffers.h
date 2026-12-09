#ifndef XTR_RACE_BUFFERS_H
#define XTR_RACE_BUFFERS_H

#include "frontend_services.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_RACE_BUFFER_ALLOCATE = 0x8ddd7e, XTR_RACE_BUFFER_RELEASE = 0x8dde60,
    XTR_RACE_BUFFER_DRAIN = 0x8ddefe,
    XTR_RACE_REGISTRY = 0x8dcec2, XTR_RACE_REGISTRY_SUM = 0x8dd1e2,
};

typedef struct {
    XtrMenuMemory memory;
    XtrCallbackState *frame;
    XtrFrontServices *services;
} XtrRaceBuffers;

XtrFrontServiceFault xtr_race_buffer_step(XtrRaceBuffers);
XtrFrontServiceFault xtr_race_buffer_work(XtrRaceBuffers, uint32_t size, bool fast, uint32_t *address);
XtrFrontServiceFault xtr_race_buffer_reserve_workspace(XtrRaceBuffers, uint32_t size, uint32_t *address);
XtrFrontServiceFault xtr_race_buffer_release_workspace(XtrRaceBuffers);
XtrFrontServiceFault xtr_race_buffer_release(XtrRaceBuffers, uint32_t address);
XtrFrontServiceFault xtr_race_buffer_drain(XtrRaceBuffers);

#ifdef __cplusplus
}
#endif
#endif
