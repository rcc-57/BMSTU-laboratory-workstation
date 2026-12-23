#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "lab_experiment.h"
#include <stdio.h>

void lab_trace_begin(LabTrace *trace, bool simulated, double now)
{
    trace->count = 0;
    trace->start = now;
    trace->simulated = simulated;
    trace->has_source = false;
    trace->recording = true;
}

void lab_trace_add(LabTrace *trace, LabTracePoint sample)
{
    if (!trace->recording) return;
    if (trace->count == LAB_TRACE_CAPACITY) { trace->recording = false; return; }
    trace->samples[trace->count++] = sample;
    trace->has_source |= sample.has_source;
}

LabTracePoint lab_trace_at(const LabTrace *trace, unsigned index)
{
    return trace->samples[index];
}

bool lab_trace_export(const LabTrace *trace, const char *path)
{
    wchar_t file_path[260];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, file_path, 260)) return false;
    /* Exclusive creation prevents a second experiment from replacing the first. */
    FILE *file = NULL;
    if (_wfopen_s(&file, file_path, L"wbx") != 0 || !file) return false;
    bool ok = fprintf(file, "seconds,temperature_C,resistance_Ohm,voltage_V,current_A,target_C,fan_V,fan_limit_V,simulation%s\r\n",
                     trace->has_source ? ",fan_current_A" : "") > 0;
    for (unsigned i = 0; ok && i < trace->count; ++i) {
        LabTracePoint point = trace->samples[i];
        char resistance[36] = "", electrical[72] = "", fan_current[36] = "";
        if (point.has_resistance) snprintf(resistance, sizeof(resistance), "%.8g", point.resistance);
        if (trace->simulated || point.has_source)
            snprintf(electrical, sizeof(electrical), "%.8g,%.8g,%.8g", point.voltage, point.current, point.target);
        else
            snprintf(electrical, sizeof(electrical), ",,");
        if (point.has_source) snprintf(fan_current, sizeof(fan_current), ",%.8g", point.fan_current);
        else if (trace->has_source) snprintf(fan_current, sizeof(fan_current), ",");
        ok = fprintf(file, "%.6f,%.8g,%s,%s,%.8g,%.8g,%d%s\r\n", point.time - trace->start,
                     point.temperature, resistance, electrical, point.fan, point.fan_max, trace->simulated, fan_current) > 0;
    }
    return fclose(file) == 0 && ok;
}
