#ifndef INSTRUMENT_UI_H
#define INSTRUMENT_UI_H

#include "akip_device.h"
#include "gpd_device.h"
#include "itech_device.h"
#include "lab_experiment.h"
#include "thermal_control.h"

#define SOURCE_HISTORY 128

typedef struct {
    double time, voltage, current;
    ItechMode mode;
} SourceSample;

typedef struct {
    bool active;
    unsigned stage, received, missed, rejected;
    float saved_interval;
    double started, first, best_period;
    char result[120];
} PollTest;

typedef struct {
    AkipDevice device;
    char port[16];
    char ports[AKIP_PORTS][16];
    char port_labels[AKIP_PORTS][192];
    int port_count, terminator_index;
    char export_path[260];
    char export_message[120];
    bool auto_scroll, open_demo, open_source;
    PollTest poll_test;
    GpdDevice source;
    ItechDevice itech;
    char source_port[16];
    int baud_index, source_kind;
    bool wiring_confirmed, limits_confirmed;
    LabLimits limits, demo_limits;
    LabModel model;
    LabTrace trace;
    ThermalSettings thermal_settings;
    ThermalRun thermal;
    bool thermal_wiring, thermal_protection;
    int experiment_kind;
    SourceSample source_history[SOURCE_HISTORY];
    unsigned source_history_start, source_history_count;
    float target, fan, fan_max;
    bool demo_output, demo_pid;
    double model_at, next_record;
    unsigned trace_received;
    char trace_path[260], trace_message[120];
} InstrumentState;

void instrument_ui_style(void);
void instrument_ui_init(InstrumentState *state);
void instrument_ui_tick(InstrumentState *state, double now);
void instrument_ui_draw(InstrumentState *state, double now);
void instrument_ui_draw_comparison(AkipDevice *device, const char *port, double now);
bool instrument_ui_card(const char *id);
void instrument_ui_port_picker(const InstrumentState *state, const char *id, char port[16], const char *exclude);
void lab_ui_draw_source(InstrumentState *state, double now);
void lab_ui_draw_experiment(InstrumentState *state, double now);
void lab_ui_tick(InstrumentState *state, double now);

#endif
