#ifndef GPD_DEVICE_H
#define GPD_DEVICE_H

#include "lab_model.h"

typedef enum {
    GPD_IDLE, GPD_IDENTIFY, GPD_STATUS, GPD_UOUT, GPD_IOUT,
    GPD_USET, GPD_ISET, GPD_VERIFY_FIRST, GPD_VERIFY_SECOND
} GpdRequest;

typedef struct {
    void *port;
    GpdRequest pending, verify_setting;
    bool identified, ready, output, independent, cv, armed, fault;
    bool verify_on, verify_off, applying, voltage_first, settings_verified;
    double voltage, current, measured_at, next, deadline, last_byte;
    int millivolts, milliamps;
    LabSetpoint target;
    LabLimits limits;
    unsigned char reply[160];
    unsigned used;
    char identity[160], message[160];
} GpdDevice;

bool gpd_connect(GpdDevice *g, const char *port, unsigned baud, double now);
void gpd_tick(GpdDevice *g, double now);
bool gpd_can_apply(const GpdDevice *g);
void gpd_apply(GpdDevice *g, LabLimits limits, double now);
void gpd_enable(GpdDevice *g, double now);
void gpd_disable(GpdDevice *g, double now);
void gpd_disconnect(GpdDevice *g);

#endif
