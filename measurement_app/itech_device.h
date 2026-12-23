#ifndef ITECH_DEVICE_H
#define ITECH_DEVICE_H

#include "lab_model.h"

typedef enum { ITECH_MODE_UNKNOWN, ITECH_MODE_CV, ITECH_MODE_CC } ItechMode;

typedef struct {
    void *session;
    bool ready, output, independent, other_channels_zero, armed, fault, settings_verified;
    bool thermal, channel3_zero;
    ItechMode mode;
    double voltage, current, measured_at, next_poll;
    double fan_voltage, fan_current;
    int millivolts, milliamps;
    int fan_mv, fan_ma;
    LabSetpoint fan_setpoint;
    LabLimits limits;
    char identity[128], address[256], message[300];
} ItechDevice;

bool itech_connect(ItechDevice *device, double now);
void itech_tick(ItechDevice *device, double now);
bool itech_can_apply(const ItechDevice *device);
bool itech_limits_match(const ItechDevice *device, LabLimits limits);
void itech_apply(ItechDevice *device, LabLimits limits, double now);
void itech_enable(ItechDevice *device, double now);
void itech_disable(ItechDevice *device, double now);
bool itech_thermal_start(ItechDevice *device, LabLimits limits, LabSetpoint fan, double now);
bool itech_thermal_update(ItechDevice *device, double voltage, double now);
void itech_disconnect(ItechDevice *device);

#endif
