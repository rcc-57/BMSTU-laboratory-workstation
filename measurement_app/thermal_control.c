#include "thermal_control.h"
#include <math.h>

/* Bound the age of a sample independently of the meter's retry policy. */
#define THERMAL_SAMPLE_AGE 1.5

static bool temperature_available(const AkipDevice *meter, double now)
{
    return meter->connection == AKIP_ONLINE && meter->acquiring && meter->has_reading &&
           meter->received && meter->temperature_unit && !meter->timeouts &&
           (meter->reading.function == 6 || (meter->reading.function == 10 &&
            meter->reading.rtd_resistance_valid)) && meter->reading.numeric &&
           isfinite(meter->reading.si_value) && now - meter->last_read_time <= THERMAL_SAMPLE_AGE;
}

static bool settings_valid(const ThermalSettings *settings, LabSetpoint *fan)
{
    LabSetpoint heater;
    const double values[] = {settings->target, settings->trip_temperature, settings->duration,
        settings->rise_rate, settings->kp, settings->ki, settings->kd, settings->fan_voltage,
        settings->fan_limit, settings->fan_current};
    for (unsigned i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!isfinite(values[i]) || values[i] < 0) return false;
    LabLimits limits = settings->heater;
    limits.voltage = limits.max_voltage;
    limits.current = limits.max_current;
    if (!lab_limit_output(&limits, &heater) || !heater.millivolts || !heater.milliamps ||
        settings->target >= settings->trip_temperature || settings->duration <= 0 ||
        settings->rise_rate <= 0 || settings->kp <= 0 || settings->ki <= 0 ||
        settings->fan_voltage > settings->fan_limit || settings->fan_limit > 30 ||
        settings->fan_current > 3 || (settings->fan_voltage > 0 &&
        (settings->fan_voltage < 0.001 || settings->fan_current < 0.001))) return false;
    *fan = (LabSetpoint){.millivolts = (int)floor(settings->fan_voltage * 1000),
        .milliamps = settings->fan_voltage > 0 ? (int)floor(settings->fan_current * 1000) : 1};
    return true;
}

bool thermal_ready(const ThermalSettings *settings, const AkipDevice *meter,
                   const ItechDevice *source, double now)
{
    LabSetpoint fan;
    return itech_can_apply(source) && !source->output && now - source->measured_at < 2 &&
           meter->interval <= 0.5f && temperature_available(meter, now) &&
           meter->reading.si_value < settings->trip_temperature && settings_valid(settings, &fan);
}

static void record(LabTrace *trace, const ThermalRun *run, const AkipDevice *meter, const ItechDevice *source)
{
    lab_trace_add(trace, (LabTracePoint){
        .time = meter->last_read_time, .temperature = meter->reading.si_value,
        .resistance = meter->reading.rtd_resistance, .has_resistance = meter->reading.rtd_resistance_valid,
        .voltage = source->voltage, .current = source->current, .target = run->settings.target,
        .fan = source->fan_voltage, .fan_max = run->settings.fan_limit, .has_source = true,
        .fan_current = source->fan_current
    });
}

bool thermal_start(ThermalRun *run, const ThermalSettings *settings, const AkipDevice *meter,
                   ItechDevice *source, LabTrace *trace, double now)
{
    LabSetpoint fan;
    if (run->running || trace->recording || !thermal_ready(settings, meter, source, now) ||
        !settings_valid(settings, &fan)) return false;
    LabLimits heater = settings->heater;
    heater.current = heater.max_current;
    if (!itech_thermal_start(source, heater, fan, now)) {
        run->message = "Пуск ПИД не подтверждён. Проверьте состояние источника.";
        return false;
    }
    *run = (ThermalRun){.settings = *settings, .temperature = meter->reading.si_value,
        .sample_at = meter->last_read_time, .stop_at = now + settings->duration, .received = meter->received,
        .missed = meter->missed, .rejected = meter->rejected, .function = meter->reading.function,
        .unit = meter->temperature_unit, .running = true};
    lab_trace_begin(trace, false, meter->last_read_time);
    record(trace, run, meter, source);
    return true;
}

void thermal_stop(ThermalRun *run, ItechDevice *source, LabTrace *trace, double now, const char *reason)
{
    if (!run->running) return;
    run->running = false;
    trace->recording = false;
    run->message = reason;
    if (source->ready && (source->thermal || source->output)) itech_disable(source, now);
}

void thermal_tick(ThermalRun *run, const AkipDevice *meter, ItechDevice *source, LabTrace *trace, double now)
{
    if (!run->running) return;
    const ThermalSettings *settings = &run->settings;
    const char *reason = NULL;
    if (!source->ready || !source->thermal || !source->output)
        reason = "ПИД остановлен: источник отключён или связь потеряна.";
    else if (!temperature_available(meter, now) || meter->missed != run->missed ||
             meter->rejected != run->rejected || meter->reading.function != run->function ||
             meter->temperature_unit != run->unit)
        reason = "ПИД остановлен: потеря или изменение данных температурного датчика.";
    else if (meter->reading.si_value >= settings->trip_temperature) {
        if (meter->received != run->received) record(trace, run, meter, source);
        reason = "ПИД остановлен: достигнут температурный предел.";
    } else if (now >= run->stop_at)
        reason = "ПИД остановлен по таймеру.";
    else if (!trace->recording || trace->count == LAB_TRACE_CAPACITY)
        reason = "ПИД остановлен: запись завершена. Сохраните CSV.";
    if (reason) {
        thermal_stop(run, source, trace, now, reason);
        return;
    }
    if (meter->received == run->received) return;

    double temperature = meter->reading.si_value;
    double dt = meter->last_read_time - run->sample_at;
    if (!(dt > 0) || dt > THERMAL_SAMPLE_AGE) {
        thermal_stop(run, source, trace, now, "ПИД остановлен: нарушен интервал измерений температуры.");
        return;
    }
    double error = settings->target - temperature;
    double pd = settings->kp * error - settings->kd * (temperature - run->temperature) / dt;
    double ceiling = settings->heater.max_voltage;
    double integral = fmax(0, fmin(ceiling, run->integral + settings->ki * error * dt));
    double upper = fmin(ceiling, source->millivolts / 1000.0 + settings->rise_rate * dt);
    double demand = pd + integral;
    if (!isfinite(demand)) {
        thermal_stop(run, source, trace, now, "ПИД остановлен: ошибка вычисления.");
        return;
    }
    double voltage = fmax(0, fmin(upper, demand));
    bool power_limited = voltage * settings->heater.max_current > settings->heater.max_power;
    if (error <= 0 || (demand <= upper && !power_limited && source->mode != ITECH_MODE_CC))
        run->integral = integral;

    run->temperature = temperature;
    run->sample_at = meter->last_read_time;
    run->received = meter->received;
    record(trace, run, meter, source);
    if (trace->count == LAB_TRACE_CAPACITY) {
        thermal_stop(run, source, trace, now, "ПИД остановлен: запись заполнена. Сохраните CSV.");
        return;
    }
    if (!itech_thermal_update(source, voltage, now))
        thermal_stop(run, source, trace, now, "ПИД остановлен: источник не подтвердил управление.");
}
