#include "../itech_device.c"

static int failures, configured_mv, configured_ma, writes, off_writes, on_writes;
static bool output_on, other_channel_on, drop_reply;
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
    else if (!strcmp(wire, "MEAS:VOLT:ALL?\n") || !strcmp(wire, "MEAS:CURR:ALL?\n"))
        strcpy_s(response, sizeof(response), "0, 0, 0\n");
    else if (!strcmp(wire, "APP:VOLT?\n"))
        snprintf(response, sizeof(response), "%.3f, %d, 0\n", configured_mv / 1000.0, other_channel_on);
    else if (!strcmp(wire, "APP:CURR?\n"))
        snprintf(response, sizeof(response), "%.3f, 3.1, 3.1\n", configured_ma / 1000.0);
    else if (!strcmp(wire, "*IDN?\n"))
        strcpy_s(response, sizeof(response), "ITECH Ltd., IT6322A, TEST, V1.12\n");
    else if (!strcmp(wire, "OUTP 0\n")) {
        ++off_writes;
        output_on = false;
    } else if (!strcmp(wire, "OUTP 1\n")) {
        ++on_writes;
        output_on = true;
    } else {
        double voltage, current;
        if (sscanf_s(wire, "APPL CH1,%lf,%lf", &voltage, &current) != 2) {
            CHECK(false);
            return -1;
        }
        ++writes;
        configured_mv = (int)lround(voltage * 1000);
        configured_ma = (int)lround(current * 1000);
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

int main(void)
{
    VisaSession *session = calloc(1, sizeof(*session));
    if (!session) return 1;
    session->instrument = 1;
    session->close = fake_close;
    session->write = fake_write;
    session->read = fake_read;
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
    other_channel_on = true;
    itech_apply(&source, limited, 1);
    CHECK(!writes && !itech_can_apply(&source));
    other_channel_on = false;
    CHECK(read_state(&source, 2));
    itech_apply(&source, limited, 2);
    CHECK(writes == 1 && source.settings_verified && configured_mv == 9000 && configured_ma == 500);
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
    if (!failures) puts("IT6322A readout, guard conditions, setpoint readback and timeout shutdown passed.");
    return failures != 0;
}
