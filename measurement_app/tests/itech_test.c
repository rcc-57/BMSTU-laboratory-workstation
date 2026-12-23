#include "../itech_device.c"
#include "../thermal_control.h"

static int failures, configured_mv[3], configured_ma[3], writes, off_writes, on_writes;
static int fan_measured_mv;
static bool output_on, drop_reply;
static char response[128];

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)

static ViStatus WINAPI fake_close(ViObject object)
{
    (void)object;
    return 0;
}

static ViStatus WINAPI fake_write(ViObject object, const char *wire, uint32_t length, uint32_t *sent)
{
    (void)object;
    *sent = length;
    response[0] = 0;
    if (!strcmp(wire, "OUTP?\n")) snprintf(response, sizeof(response), "%d\n", output_on);
    else if (!strcmp(wire, "OUTP:SER?\n") || !strcmp(wire, "OUTP:PAR?\n") || !strcmp(wire, "OUTP:TRAC?\n"))
        strcpy_s(response, sizeof(response), "0\n");
    else if (!strcmp(wire, "STAT:QUES:INST:ISUM1:COND?\n"))
        strcpy_s(response, sizeof(response), output_on ? "1\n" : "0\n");
    else if (!strcmp(wire, "MEAS:VOLT:ALL?\n"))
        snprintf(response, sizeof(response), "0, %.3f, 0\n", output_on ? fan_measured_mv / 1000.0 : 0);
    else if (!strcmp(wire, "MEAS:CURR:ALL?\n"))
        strcpy_s(response, sizeof(response), "0, 0, 0\n");
    else if (!strcmp(wire, "APP:VOLT?\n"))
        snprintf(response, sizeof(response), "%.3f, %.3f, %.3f\n",
                 configured_mv[0] / 1000.0, configured_mv[1] / 1000.0, configured_mv[2] / 1000.0);
    else if (!strcmp(wire, "APP:CURR?\n"))
        snprintf(response, sizeof(response), "%.3f, %.3f, %.3f\n",
                 configured_ma[0] / 1000.0, configured_ma[1] / 1000.0, configured_ma[2] / 1000.0);
    else if (!strcmp(wire, "*IDN?\n"))
        strcpy_s(response, sizeof(response), "ITECH Ltd., IT6322A, TEST, V1.12\n");
    else if (!strcmp(wire, "OUTP 0\n")) {
        ++off_writes;
        output_on = false;
    } else if (!strcmp(wire, "OUTP 1\n")) {
        ++on_writes;
        output_on = true;
    } else {
        int channel;
        double voltage, current;
        if (sscanf_s(wire, "APPL CH%d,%lf,%lf", &channel, &voltage, &current) != 3 ||
            channel < 1 || channel > 2) {
            CHECK(false);
            return -1;
        }
        ++writes;
        configured_mv[channel - 1] = (int)lround(voltage * 1000);
        configured_ma[channel - 1] = (int)lround(current * 1000);
        if (output_on && channel == 1) CHECK(voltage * current <= 4.5);
    }
    return 0;
}

static ViStatus WINAPI fake_read(ViObject object, char *buffer, uint32_t capacity, uint32_t *count)
{
    (void)object;
    if (drop_reply || !response[0]) return -1;
    size_t size = strlen(response);
    if (size > capacity) return -1;
    memcpy(buffer, response, size);
    *count = (uint32_t)size;
    return 0;
}

static VisaSession *fake_session(void)
{
    VisaSession *session = calloc(1, sizeof(*session));
    if (!session) return NULL;
    session->instrument = 1;
    session->close = fake_close;
    session->write = fake_write;
    session->read = fake_read;
    configured_ma[1] = configured_ma[2] = 3100;
    return session;
}

static void check_thermal(void)
{
    static LabTrace trace;
    VisaSession *session = fake_session();
    CHECK(session != NULL);
    if (!session) return;
    ItechDevice source = {.session = session, .ready = true};
    ThermalRun run = {0};
    ThermalSettings settings = {
        .heater = {.max_voltage = 10, .max_current = 1, .max_power = 1},
        .target = 40, .trip_temperature = 55, .duration = 5, .rise_rate = 20,
        .kp = 1, .ki = 0.2, .kd = 0.1, .fan_voltage = 3, .fan_limit = 5, .fan_current = 0.12
    };
    AkipDevice meter = {.connection = AKIP_ONLINE, .acquiring = true, .has_reading = true,
        .received = 1, .interval = 0.4f, .temperature_unit = 1,
        .reading = {.function = 10, .si_value = 25, .numeric = true,
                   .rtd_resistance_valid = true, .rtd_resistance = 109.7}};
    CHECK(read_state(&source, 0));
    int enables = on_writes;
    meter.reading.rtd_resistance_valid = false;
    CHECK(!thermal_start(&run, &settings, &meter, &source, &trace, 0));
    meter.reading.rtd_resistance_valid = true;
    settings.fan_limit = 2;
    CHECK(!thermal_start(&run, &settings, &meter, &source, &trace, 0));
    settings.fan_limit = 5;
    CHECK(!thermal_start(&run, &settings, &meter, &source, &trace, 1.6));
    configured_mv[2] = 5000;
    CHECK(!thermal_start(&run, &settings, &meter, &source, &trace, 0));
    configured_mv[2] = 0;
    CHECK(read_state(&source, 0));
    CHECK(on_writes == enables && !output_on);
    fan_measured_mv = 2900;
    CHECK(thermal_start(&run, &settings, &meter, &source, &trace, 0));
    CHECK(trace.recording && trace.has_source && trace.count == 1 && source.thermal && output_on);
    CHECK(!itech_can_apply(&source) && configured_mv[0] == 0 &&
          configured_mv[1] == 3000 && configured_ma[1] == 120);
    int updates = writes;
    thermal_tick(&run, &meter, &source, &trace, 0.1);
    CHECK(writes == updates);
    ++meter.received;
    meter.last_read_time = 0.4;
    thermal_tick(&run, &meter, &source, &trace, 0.4);
    CHECK(run.running && configured_mv[0] == 2828 && configured_ma[0] == 353);
    CHECK(trace.count == 2 && trace.samples[1].has_resistance && trace.samples[1].fan == 2.9);
    int disables = off_writes;
    ++meter.received;
    meter.last_read_time = 0.8;
    meter.reading.si_value = 55;
    thermal_tick(&run, &meter, &source, &trace, 0.8);
    CHECK(!run.running && !trace.recording && !output_on && off_writes == disables + 1);
    CHECK(configured_mv[0] == 0 && configured_mv[1] == 0 && source.other_channels_zero && !source.thermal);
    CHECK(trace.count == 3 && trace.samples[2].temperature == 55);

    meter.reading.si_value = 25;
    CHECK(thermal_start(&run, &settings, &meter, &source, &trace, 0.9));
    ++meter.missed;
    thermal_tick(&run, &meter, &source, &trace, 1.0);
    CHECK(!run.running && !output_on && off_writes == disables + 2);

    CHECK(thermal_start(&run, &settings, &meter, &source, &trace, 1.1));
    thermal_tick(&run, &meter, &source, &trace, 2.4);
    CHECK(!run.running && !output_on && off_writes == disables + 3);

    meter.last_read_time = 2.5;
    settings.duration = 0.25;
    CHECK(thermal_start(&run, &settings, &meter, &source, &trace, 2.5));
    thermal_tick(&run, &meter, &source, &trace, 2.8);
    CHECK(!run.running && !output_on && off_writes == disables + 4);

    CHECK(thermal_start(&run, &settings, &meter, &source, &trace, 2.9));
    fan_measured_mv = 3600;
    itech_tick(&source, 3.4);
    thermal_tick(&run, &meter, &source, &trace, 3.4);
    CHECK(!run.running && !output_on && source.fault && off_writes == disables + 5);
}

int main(void)
{
    VisaSession *session = fake_session();
    if (!session) return 1;
    ItechDevice source = {.session = session};
    CHECK(matching_resource("USB0::0x2EC7::0x6300::TEST::INSTR"));
    CHECK(!matching_resource("USB0::0x2EC7::0x6301::TEST::INSTR"));
    CHECK(read_identity(session, source.identity));
    CHECK(read_state(&source, 0));
    CHECK(!output_on && !writes && !on_writes);
    source.ready = true;
    LabLimits limited = {18, 1, 20, 2, 4.5};
    itech_enable(&source, 1);
    CHECK(!on_writes);
    configured_mv[1] = 1000;
    itech_apply(&source, limited, 1);
    CHECK(!writes && !itech_can_apply(&source));
    configured_mv[1] = 0;
    CHECK(read_state(&source, 2));
    itech_apply(&source, limited, 2);
    CHECK(writes == 1 && source.settings_verified && configured_mv[0] == 9000 && configured_ma[0] == 500);
    itech_enable(&source, 3);
    CHECK(output_on && source.mode == ITECH_MODE_CV && on_writes == 1);
    itech_disable(&source, 4);
    CHECK(!output_on && off_writes == 1 && !source.armed && !source.settings_verified);
    itech_apply(&source, limited, 5);
    itech_enable(&source, 6);
    CHECK(output_on && source.armed && on_writes == 2);
    drop_reply = true;
    itech_tick(&source, 7);
    CHECK(source.fault && !source.session && !output_on && off_writes == 2);
    drop_reply = false;
    check_thermal();
    if (!failures) puts("IT6322A manual controls, heating PID, fan limits and shutdown passed.");
    return failures != 0;
}
