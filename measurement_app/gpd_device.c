#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "gpd_device.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool send_text(GpdDevice *g, const char *text, char ending)
{
    char line[24];
    int size = snprintf(line, sizeof(line), "%s%c", text, ending);
    if (size <= 0 || size >= (int)sizeof(line)) return false;
    DWORD written = 0;
    return WriteFile(g->port, line, (DWORD)size, &written, NULL) && written == (DWORD)size;
}

static void fail(GpdDevice *g, const char *message)
{
    bool check_panel = g->armed || g->verify_on || g->verify_off || g->output;
    gpd_disconnect(g);
    g->fault = true;
    snprintf(g->message, sizeof(g->message), "%s%s", message,
             check_panel ? " Turn output off at the instrument and verify the panel." : "");
}

static bool query(GpdDevice *g, GpdRequest request, const char *text, double now)
{
    if (!PurgeComm(g->port, PURGE_RXCLEAR) || !send_text(g, text, '\r')) {
        fail(g, "COM query failed.");
        return false;
    }
    g->pending = request;
    g->used = 0;
    g->deadline = now + 1.5;
    return true;
}

bool gpd_connect(GpdDevice *g, const char *port, unsigned baud, double now)
{
    if (g->port || strncmp(port, "COM", 3) || !port[3] ||
        strspn(port + 3, "0123456789") != strlen(port + 3) || strlen(port) > 8)
        return false;
    *g = (GpdDevice){0};
    char path[20];
    snprintf(path, sizeof(path), "\\\\.\\%s", port);
    HANDLE handle = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        snprintf(g->message, sizeof(g->message), "Cannot open %s (Windows %lu).", port, (unsigned long)GetLastError());
        return false;
    }
    g->port = handle;
    DCB config = {0};
    config.DCBlength = sizeof(config);
    COMMTIMEOUTS timeouts = {0};
    timeouts.ReadIntervalTimeout = MAXDWORD;
    timeouts.WriteTotalTimeoutConstant = 120;
    if (!GetCommState(handle, &config)) {
        fail(g, "Cannot read COM configuration.");
        return false;
    }
    config.BaudRate = baud;
    config.ByteSize = 8;
    config.Parity = NOPARITY;
    config.StopBits = ONESTOPBIT;
    config.fBinary = TRUE;
    config.fParity = config.fOutxCtsFlow = config.fOutxDsrFlow = FALSE;
    config.fDtrControl = DTR_CONTROL_DISABLE;
    config.fRtsControl = RTS_CONTROL_DISABLE;
    config.fDsrSensitivity = config.fOutX = config.fInX = FALSE;
    config.fErrorChar = config.fNull = config.fAbortOnError = FALSE;
    if (!SetCommState(handle, &config) || !SetCommTimeouts(handle, &timeouts)) {
        fail(g, "Cannot configure COM port.");
        return false;
    }
    snprintf(g->message, sizeof(g->message), "Reading instrument identification...");
    return query(g, GPD_IDENTIFY, "*IDN?", now);
}

static bool supported_identity(const unsigned char *reply)
{
    const char *text = (const char *)reply;
    if (strncmp(text, "GW INSTEK,", 10)) return false;
    text += 10;
    while (*text == ' ') ++text;
    const char *models[] = {"GPD-2303S", "GPD-3303S", "GPD-4303S"};
    for (unsigned i = 0; i < sizeof(models) / sizeof(models[0]); ++i) {
        size_t length = strlen(models[i]);
        if (!strncmp(text, models[i], length) && (text[length] == ',' || text[length] == ' ' || !text[length]))
            return true;
    }
    return false;
}

static bool number_reply(const unsigned char *reply, char unit, double max, double *value)
{
    const char *start = (const char *)reply;
    char *end;
    *value = strtod(start, &end);
    if (end == start || !isfinite(*value) || *value < 0 || *value > max) return false;
    while (*end == ' ') ++end;
    if (*end == unit) ++end;
    while (*end == ' ') ++end;
    return *end == '\0';
}

static void write_setting(GpdDevice *g, bool voltage, GpdRequest verify, double now)
{
    char command[20];
    int milli = voltage ? g->target.millivolts : g->target.milliamps;
    snprintf(command, sizeof(command), "%s1:%d.%03d", voltage ? "VSET" : "ISET", milli / 1000, milli % 1000);
    if (!send_text(g, command, '\n')) {
        fail(g, "Setting transmission failed.");
        return;
    }
    /* Leave a processing interval between the write and its readback. */
    g->pending = GPD_IDLE;
    g->next = now + 0.08;
    g->settings_verified = false;
    g->applying = true;
    g->verify_setting = verify;
}

static void finish_reply(GpdDevice *g, double now)
{
    GpdRequest request = g->pending;
    g->pending = GPD_IDLE;
    g->reply[g->used] = '\0';
    double value;
    switch (request) {
    case GPD_IDENTIFY:
        if (!supported_identity(g->reply)) {
            char identity[sizeof(g->identity)];
            snprintf(identity, sizeof(identity), "%s", (const char *)g->reply);
            fail(g, "Unrecognized instrument ID. Check the nameplate and baud rate.");
            snprintf(g->identity, sizeof(g->identity), "%s", identity);
            return;
        }
        snprintf(g->identity, sizeof(g->identity), "%s", (const char *)g->reply);
        g->identified = true;
        query(g, GPD_STATUS, "STATUS?", now);
        return;
    case GPD_STATUS: {
        unsigned status = g->reply[0];
        g->output = (status & 32) != 0;
        g->cv = (status & 1) != 0;
        g->independent = (status & 12) == 4;
        if ((status & 12) == 0 || (status & 192) == 192) {
            fail(g, "Invalid binary STATUS reply."); return;
        }
        if ((g->verify_on && !g->output) || (g->verify_off && g->output) ||
            (g->armed && !g->independent)) {
            fail(g, "Output state or channel mode could not be verified."); return;
        }
        if (g->verify_off) g->armed = false;
        g->verify_on = g->verify_off = false;
        query(g, GPD_UOUT, "VOUT1?", now);
        return;
    }
    case GPD_UOUT:
        if (!number_reply(g->reply, 'V', 32.5, &g->voltage)) { fail(g, "Invalid voltage reply."); return; }
        query(g, GPD_IOUT, "IOUT1?", now);
        return;
    case GPD_IOUT:
        if (!number_reply(g->reply, 'A', 3.3, &g->current)) { fail(g, "Invalid current reply."); return; }
        if (g->armed && g->output &&
            (g->voltage > g->limits.max_voltage + 0.03 || g->current > g->limits.max_current + 0.01 ||
             g->voltage * g->current > g->limits.max_power + 0.03)) {
            fail(g, "Measured output exceeded a limit."); return;
        }
        g->measured_at = now;
        if (!g->ready) {
            query(g, GPD_USET, "VSET1?", now);
            return;
        }
        break;
    case GPD_USET:
        if (!number_reply(g->reply, 'V', 32, &value)) { fail(g, "Invalid voltage setpoint reply."); return; }
        g->millivolts = (int)lround(value * 1000);
        query(g, GPD_ISET, "ISET1?", now);
        return;
    case GPD_ISET:
        if (!number_reply(g->reply, 'A', 3.2, &value)) { fail(g, "Invalid current setpoint reply."); return; }
        g->milliamps = (int)lround(value * 1000);
        g->ready = true;
        snprintf(g->message, sizeof(g->message), "Instrument identified. CH1 monitoring active.");
        break;
    case GPD_VERIFY_FIRST:
    case GPD_VERIFY_SECOND: {
        bool voltage = request == GPD_VERIFY_FIRST ? g->voltage_first : !g->voltage_first;
        int target = voltage ? g->target.millivolts : g->target.milliamps;
        if (!number_reply(g->reply, voltage ? 'V' : 'A', voltage ? 32 : 3.2, &value) ||
            fabs(value * 1000 - target) >= 0.5) {
            fail(g, "Setpoint readback did not match."); return;
        }
        if (voltage) g->millivolts = target;
        else g->milliamps = target;
        if (request == GPD_VERIFY_FIRST) {
            write_setting(g, !voltage, GPD_VERIFY_SECOND, now);
            return;
        }
        g->applying = false;
        g->settings_verified = true;
        snprintf(g->message, sizeof(g->message), "%s",
                 g->target.limited ? "Limited setpoints verified." : "Setpoints verified.");
        break;
    }
    default: return;
    }
    g->next = now + 0.35;
}

void gpd_tick(GpdDevice *g, double now)
{
    if (!g->port) return;
    if (g->pending == GPD_IDLE) {
        if (now < g->next) return;
        if (g->applying) {
            GpdRequest verify = g->verify_setting;
            bool voltage = verify == GPD_VERIFY_FIRST ? g->voltage_first : !g->voltage_first;
            query(g, verify, voltage ? "VSET1?" : "ISET1?", now);
        } else {
            query(g, GPD_STATUS, "STATUS?", now);
        }
        return;
    }
    unsigned char bytes[160];
    DWORD count = 0;
    DWORD errors = 0;
    if (!ClearCommError(g->port, &errors, NULL) || errors ||
        !ReadFile(g->port, bytes, sizeof(bytes), &count, NULL)) {
        fail(g, "Source connection lost."); return;
    }
    for (DWORD i = 0; i < count; ++i) {
        unsigned char byte = bytes[i];
        if (g->pending == GPD_STATUS) {
            g->reply[g->used++] = byte;
            finish_reply(g, now);
            return;
        }
        if (byte == '\r' || byte == '\n') {
            if (!g->used) continue;
            finish_reply(g, now);
            return;
        }
        if (byte < 32 || byte > 126 || g->used >= sizeof(g->reply) - 1) {
            fail(g, "Unexpected bytes in source reply."); return;
        }
        g->reply[g->used++] = byte;
        g->last_byte = now;
    }
    if (g->used && now - g->last_byte >= 0.075) finish_reply(g, now);
    else if (now >= g->deadline) fail(g, "The source did not reply. Check cable, COM and baud rate.");
}

bool gpd_can_apply(const GpdDevice *g)
{
    return g->port && g->ready && g->independent && g->pending == GPD_IDLE &&
           !g->applying && !g->verify_on && !g->verify_off && (!g->output || g->armed);
}

void gpd_apply(GpdDevice *g, LabLimits limits, double now)
{
    LabSetpoint setpoint;
    if (!gpd_can_apply(g) || !lab_limit_output(&limits, &setpoint)) return;
    if (g->output && (limits.max_voltage != g->limits.max_voltage ||
                      limits.max_current != g->limits.max_current ||
                      limits.max_power != g->limits.max_power)) {
        snprintf(g->message, sizeof(g->message), "Turn the output off to change limits.");
        return;
    }
    g->limits = limits;
    g->target = setpoint;
    /* Change the decreasing side first so an intermediate pair cannot
     * exceed both the old and new power envelopes. */
    g->voltage_first = setpoint.millivolts <= g->millivolts;
    write_setting(g, g->voltage_first, GPD_VERIFY_FIRST, now);
}

void gpd_enable(GpdDevice *g, double now)
{
    if (!gpd_can_apply(g) || g->output || !g->settings_verified) return;
    g->armed = true;
    if (!send_text(g, "OUT1", '\n')) { fail(g, "Enabling output failed."); return; }
    g->verify_on = true;
    g->next = now + 0.08;
    snprintf(g->message, sizeof(g->message), "Waiting for output confirmation.");
}

void gpd_disable(GpdDevice *g, double now)
{
    if (!g->port || !g->identified) return;
    g->armed = true;
    if (!send_text(g, "OUT0", '\n')) { fail(g, "Disabling output failed."); return; }
    g->pending = GPD_IDLE;
    g->applying = g->verify_on = g->settings_verified = false;
    g->verify_off = true;
    g->next = now + 0.15;
    snprintf(g->message, sizeof(g->message), "Waiting for output-off confirmation.");
}

void gpd_disconnect(GpdDevice *g)
{
    if (g->port) {
        if (g->armed) send_text(g, "OUT0", '\n');
        CloseHandle(g->port);
    }
    *g = (GpdDevice){0};
}
