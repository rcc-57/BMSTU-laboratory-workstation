#ifndef LAB_MODEL_H
#define LAB_MODEL_H

#include <stdbool.h>

typedef struct {
    double voltage, current;
    double max_voltage, max_current, max_power;
} LabLimits;

typedef struct {
    int millivolts, milliamps;
    bool limited;
} LabSetpoint;

bool lab_limit_output(const LabLimits *limits, LabSetpoint *out);

typedef struct {
    double temperature, resistance, voltage, current;
    double integral, previous_temperature;
    bool cc, limited;
} LabModel;

void lab_model_reset(LabModel *model);
void lab_model_step(LabModel *model, LabLimits limits, bool output, bool pid,
                    double target, double fan, double dt);

#endif
