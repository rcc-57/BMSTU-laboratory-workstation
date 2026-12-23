#include "lab_model.h"
#include "lab_experiment.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)

int main(void)
{
    LabLimits limits = {30, 2, 20, 1, 5};
    LabSetpoint result;
    CHECK(lab_limit_output(&limits, &result));
    CHECK(result.limited && result.millivolts == 10000 && result.milliamps == 500);
    limits.max_power = 0;
    CHECK(!lab_limit_output(&limits, &result));
    limits.max_power = NAN;
    CHECK(!lab_limit_output(&limits, &result));

    LabModel model;
    lab_model_reset(&model);
    limits = (LabLimits){3, 0.6, 24, 2, 35};
    lab_model_step(&model, limits, true, false, 45, 0, 0.1);
    CHECK(!model.cc && fabs(model.voltage - 3) < 0.001);
    limits.voltage = 12;
    lab_model_step(&model, limits, true, false, 45, 0, 0.1);
    CHECK(model.cc && fabs(model.current - 0.6) < 0.001);

    lab_model_reset(&model);
    limits = (LabLimits){22, 1.6, 24, 2, 32};
    for (unsigned i = 0; i < 3600; ++i) {
        lab_model_step(&model, limits, true, true, 45, 1, 0.1);
        CHECK(model.voltage <= limits.max_voltage && model.current <= limits.max_current &&
              model.voltage * model.current <= limits.max_power);
    }
    CHECK(fabs(model.temperature - 45) < 0.5);
    lab_model_step(&model, limits, false, true, 45, 1, 0.1);
    CHECK(model.voltage == 0 && model.current == 0 && model.integral == 0);

    static LabTrace trace;
    lab_trace_begin(&trace, true, 10.0);
    lab_trace_add(&trace, (LabTracePoint){11, 45, 10.5, 6, 0.5, 45, 1, 6, true});
    trace.recording = false;
    char directory[MAX_PATH], path[MAX_PATH];
    if (!GetTempPathA(MAX_PATH, directory) || !GetTempFileNameA(directory, "lab", 0, path)) return 1;
    if (!DeleteFileA(path)) return 1;
    CHECK(lab_trace_export(&trace, path));
    CHECK(!lab_trace_export(&trace, path));
    FILE *fixture = NULL;
    CHECK(fopen_s(&fixture, path, "r") == 0 && fixture);
    if (fixture) {
        char line[256];
        CHECK(fgets(line, sizeof(line), fixture) && strstr(line, "temperature_C,resistance_Ohm"));
        CHECK(fgets(line, sizeof(line), fixture) && strstr(line, "1.000000,45,10.5,6,0.5,45,1,6,1"));
        fclose(fixture);
    }
    remove(path);
    if (!failures) puts("Limits, CV/CC, thermal PID and CSV passed.");
    return failures != 0;
}
