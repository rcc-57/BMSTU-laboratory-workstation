#ifndef LAB_EXPERIMENT_H
#define LAB_EXPERIMENT_H

#include "lab_model.h"

#define LAB_TRACE_CAPACITY 4096

typedef struct {
    double time, temperature, resistance, voltage, current, target, fan, fan_max;
    bool has_resistance;
    bool has_source;
    double fan_current;
} LabTracePoint;

typedef struct {
    LabTracePoint samples[LAB_TRACE_CAPACITY];
    unsigned count;
    bool recording, simulated;
    bool has_source;
    double start;
} LabTrace;

void lab_trace_begin(LabTrace *trace, bool simulated, double now);
void lab_trace_add(LabTrace *trace, LabTracePoint sample);
LabTracePoint lab_trace_at(const LabTrace *trace, unsigned index);
bool lab_trace_export(const LabTrace *trace, const char *path);

#endif
