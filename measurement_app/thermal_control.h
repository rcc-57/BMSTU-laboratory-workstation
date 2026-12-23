#ifndef THERMAL_CONTROL_H
#define THERMAL_CONTROL_H

#include "akip_device.h"
#include "itech_device.h"
#include "lab_experiment.h"

typedef struct {
    LabLimits heater;
    double target, trip_temperature, duration, rise_rate;
    double kp, ki, kd;
    double fan_voltage, fan_limit, fan_current;
} ThermalSettings;

typedef struct {
    ThermalSettings settings;
    double integral, temperature, sample_at, stop_at;
    unsigned received, missed, rejected;
    int function, unit;
    bool running;
    const char *message;
} ThermalRun;

bool thermal_ready(const ThermalSettings *settings, const AkipDevice *meter,
                   const ItechDevice *source, double now);
bool thermal_start(ThermalRun *run, const ThermalSettings *settings, const AkipDevice *meter,
                   ItechDevice *source, LabTrace *trace, double now);
void thermal_tick(ThermalRun *run, const AkipDevice *meter, ItechDevice *source, LabTrace *trace, double now);
void thermal_stop(ThermalRun *run, ItechDevice *source, LabTrace *trace, double now, const char *reason);

#endif
