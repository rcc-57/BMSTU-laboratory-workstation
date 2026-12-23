#include "lab_model.h"
#include <math.h>

bool lab_limit_output(const LabLimits *limits, LabSetpoint *out)
{
    const double values[] = {limits->voltage, limits->current, limits->max_voltage,
                             limits->max_current, limits->max_power};
    for (unsigned i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!isfinite(values[i]) || values[i] < 0) return false;
    if (limits->max_voltage <= 0 || limits->max_voltage > 30 ||
        limits->max_current <= 0 || limits->max_current > 3 || limits->max_power <= 0)
        return false;

    double voltage = fmin(limits->voltage, limits->max_voltage);
    double current = fmin(limits->current, limits->max_current);
    double power = voltage * current;
    out->limited = voltage < limits->voltage || current < limits->current || power > limits->max_power;
    if (power > limits->max_power) {
        double scale = sqrt(limits->max_power / power);
        voltage *= scale;
        current *= scale;
    }
    out->millivolts = (int)floor(voltage * 1000);
    out->milliamps = (int)floor(current * 1000);
    return true;
}

void lab_model_reset(LabModel *model)
{
    *model = (LabModel){.temperature = 22, .resistance = 10, .previous_temperature = 22};
}

void lab_model_step(LabModel *model, LabLimits limits, bool output, bool pid,
                    double target, double fan, double dt)
{
    if (!(dt > 0) || dt > 1) return;
    double error = target - model->temperature;
    if (output && pid) {
        const double kp = 1.05, ki = 0.22, kd = 0.25;
        double slope = (model->temperature - model->previous_temperature) / dt;
        double ceiling = fmin(limits.voltage, limits.max_voltage);
        double proposed = model->integral + ki * error * dt;
        double proportional_derivative = kp * error - kd * slope;
        limits.voltage = fmax(0, fmin(ceiling, proportional_derivative + proposed));
        LabSetpoint candidate;
        bool saturated = !lab_limit_output(&limits, &candidate) || candidate.limited ||
                         (double)candidate.milliamps / 1000 < limits.voltage / model->resistance ||
                         proportional_derivative + proposed > ceiling;
        if ((error > 0 && !saturated) || (error < 0 && limits.voltage > 0))
            model->integral = fmax(0, fmin(ceiling, proposed));
    } else {
        model->integral = 0;
    }

    LabSetpoint setpoint;
    model->voltage = model->current = 0;
    model->cc = model->limited = false;
    if (output && lab_limit_output(&limits, &setpoint)) {
        double voltage = setpoint.millivolts / 1000.0;
        double current = setpoint.milliamps / 1000.0;
        model->cc = voltage / model->resistance > current;
        model->current = fmin(voltage / model->resistance, current);
        model->voltage = model->current * model->resistance;
        model->limited = setpoint.limited;
    }
    model->previous_temperature = model->temperature;
    double cooling = (0.25 + 0.12 * fan) * (model->temperature - 22);
    model->temperature += dt * (model->voltage * model->current - cooling) / 9;
    model->resistance = 10 * (1 + 0.00385 * (model->temperature - 22));
}
