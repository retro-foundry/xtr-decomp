#ifndef XTR_RACE_RESULTS_H
#define XTR_RACE_RESULTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTR_RESULTS_UNCHANGED, XTR_RESULTS_WAIT, XTR_RESULTS_BEGIN,
    XTR_RESULTS_PRIMARY, XTR_RESULTS_ALTERNATE
} XtrResultsAction;

typedef struct {
    XtrResultsAction action;
    uint16_t countdown;
} XtrResultsStep;

XtrResultsStep xtr_results_tick(uint16_t state, uint16_t countdown, uint32_t field, uint32_t start);

#ifdef __cplusplus
}
#endif

#endif
