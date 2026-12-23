#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "itech_device.h"
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t ViStatus;
typedef uint32_t ViObject;

typedef struct {
    HMODULE library;
    ViObject manager, instrument;
    ViStatus (WINAPI *close)(ViObject);
    ViStatus (WINAPI *attribute)(ViObject, uint32_t, uintptr_t);
    ViStatus (WINAPI *write)(ViObject, const char *, uint32_t, uint32_t *);
    ViStatus (WINAPI *read)(ViObject, char *, uint32_t, uint32_t *);
} VisaSession;

static void release(VisaSession *session)
{
    if (session->instrument) session->close(session->instrument);
    if (session->manager) session->close(session->manager);
    if (session->library) FreeLibrary(session->library);
    free(session);
}

static bool matching_resource(const char *resource)
{
    const char *separator = strstr(resource, "::");
    const char id[] = "::0x2EC7::0x6300::";
    return separator && !_strnicmp(separator, id, sizeof(id) - 1);
}

static bool open_visa(ItechDevice *device)
{
    VisaSession *session = calloc(1, sizeof(*session));
    if (!session) return false;
    session->library = LoadLibraryExW(L"visa64.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const char *reason = "Требуется 64-разрядный NI-VISA с поддержкой USBTMC.";
    if (session->library) {
        ViStatus (WINAPI *default_manager)(ViObject *);
        ViStatus (WINAPI *find)(ViObject, const char *, ViObject *, uint32_t *, char *);
        ViStatus (WINAPI *find_next)(ViObject, char *);
        ViStatus (WINAPI *open)(ViObject, const char *, uint32_t, uint32_t, ViObject *);
        /* Windows exports use the same pointer representation for these signatures. */
#define LOAD_VISA(target, name) do { \
            FARPROC address = GetProcAddress(session->library, (name)); \
            memcpy(&(target), &address, sizeof(target)); \
        } while (0)
        LOAD_VISA(default_manager, "viOpenDefaultRM");
        LOAD_VISA(find, "viFindRsrc");
        LOAD_VISA(find_next, "viFindNext");
        LOAD_VISA(open, "viOpen");
        LOAD_VISA(session->close, "viClose");
        LOAD_VISA(session->attribute, "viSetAttribute");
        LOAD_VISA(session->write, "viWrite");
        LOAD_VISA(session->read, "viRead");
#undef LOAD_VISA
        if (default_manager && find && find_next && open && session->close && session->attribute &&
            session->write && session->read && default_manager(&session->manager) >= 0) {
            ViObject list;
            uint32_t count;
            char address[256];
            unsigned matches = 0;
            reason = "ITECH не найден в VISA. Проверьте задний USB и драйвер USBTMC.";
            if (find(session->manager, "USB?*INSTR", &list, &count, address) >= 0) {
                for (uint32_t i = 0; i < count; ++i) {
                    if (i && find_next(list, address) < 0) {
                        matches = 0;
                        break;
                    }
                    if (matching_resource(address)) {
                        ++matches;
                        snprintf(device->address, sizeof(device->address), "%s", address);
                    }
                }
                session->close(list);
            }
            if (matches > 1) reason = "Найдено несколько источников ITECH. Оставьте подключённым один IT6322A.";
            if (matches == 1) {
                reason = "Не удалось открыть источник через VISA. Закройте другие программы управления прибором.";
                if (open(session->manager, device->address, 0, 500, &session->instrument) >= 0 &&
                    session->attribute(session->instrument, 0x3FFF001Au, 400) >= 0) { /* VI_ATTR_TMO_VALUE */
                    device->session = session;
                    return true;
                }
            }
        }
    }
    release(session);
    snprintf(device->message, sizeof(device->message), "%s", reason);
    return false;
}

static bool send(VisaSession *session, const char *command)
{
    char wire[100];
    int length = snprintf(wire, sizeof(wire), "%s\n", command);
    uint32_t sent;
    return length > 0 && length < (int)sizeof(wire) &&
           session->write(session->instrument, wire, (uint32_t)length, &sent) >= 0 &&
           sent == (uint32_t)length;
}

static bool query(VisaSession *session, const char *command, char reply[128])
{
    uint32_t count;
    if (!send(session, command) || session->read(session->instrument, reply, 127, &count) < 0 ||
        !count || count >= 127) return false;
    for (uint32_t i = 0; i < count; ++i)
        if (reply[i] == 0) return false;
    while (count && isspace((unsigned char)reply[count - 1])) --count;
    reply[count] = 0;
    return count > 0;
}

static void abort_session(ItechDevice *device, const char *reason)
{
    const bool may_be_on = device->armed || device->output;
    itech_disconnect(device);
    device->fault = true;
    snprintf(device->message, sizeof(device->message), "%s%s", reason, may_be_on
             ? " Проверьте и выключите выход на панели прибора." : "");
}

static bool read_flag(VisaSession *session, const char *command, bool *state)
{
    char reply[128];
    if (!query(session, command, reply) || (strcmp(reply, "0") && strcmp(reply, "1"))) return false;
    *state = reply[0] == '1';
    return true;
}

static bool read_channels(VisaSession *session, const char *command, double channels[3])
{
    char reply[128];
    if (!query(session, command, reply)) return false;
    const char *start = reply;
    for (unsigned i = 0; i < 3; ++i) {
        char *end;
        channels[i] = strtod(start, &end);
        if (start == end || !isfinite(channels[i])) return false;
        while (*end == ' ') ++end;
        if (*end != (i == 2 ? '\0' : ',')) return false;
        start = end + 1;
    }
    return true;
}

static bool read_settings(ItechDevice *device)
{
    double volts[3], amps[3];
    if (!read_channels(device->session, "APP:VOLT?", volts) ||
        !read_channels(device->session, "APP:CURR?", amps) ||
        volts[0] < 0 || volts[0] > 31.5 || amps[0] < 0 || amps[0] > 3.2 ||
        volts[1] < 0 || volts[1] > 31.5 || amps[1] < 0 || amps[1] > 3.2)
        return false;
    device->millivolts = (int)lround(volts[0] * 1000);
    device->milliamps = (int)lround(amps[0] * 1000);
    device->fan_mv = (int)lround(volts[1] * 1000);
    device->fan_ma = (int)lround(amps[1] * 1000);
    device->channel3_zero = volts[2] == 0;
    device->other_channels_zero = volts[1] == 0 && volts[2] == 0;
    return true;
}

static bool expected_channels(const ItechDevice *device)
{
    if (!device->thermal) return device->other_channels_zero;
    return device->channel3_zero && device->fan_mv == device->fan_setpoint.millivolts &&
           device->fan_ma == device->fan_setpoint.milliamps;
}

static bool read_state(ItechDevice *device, double now)
{
    VisaSession *session = device->session;
    bool series, parallel, tracking;
    char reply[128];
    double volts[3], amps[3];
    const int old_mv = device->millivolts, old_ma = device->milliamps;
    if (!read_flag(session, "OUTP?", &device->output) ||
        !read_flag(session, "OUTP:SER?", &series) ||
        !read_flag(session, "OUTP:PAR?", &parallel) ||
        !read_flag(session, "OUTP:TRAC?", &tracking) ||
        !query(session, "STAT:QUES:INST:ISUM1:COND?", reply) ||
        !read_channels(session, "MEAS:VOLT:ALL?", volts) ||
        !read_channels(session, "MEAS:CURR:ALL?", amps) || !read_settings(device))
        return false;
    char *end;
    long status = strtol(reply, &end, 10);
    if (end == reply || *end != '\0' || status < 0 || status > 65535) return false;
    device->voltage = volts[0];
    device->current = amps[0];
    device->fan_voltage = volts[1];
    device->fan_current = amps[1];
    device->independent = !series && !parallel && !tracking;
    device->mode = (status & 3) == 1 ? ITECH_MODE_CV : (status & 3) == 2 ? ITECH_MODE_CC : ITECH_MODE_UNKNOWN;
    const bool changed = old_mv != device->millivolts || old_ma != device->milliamps;
    if (changed || !device->independent || !expected_channels(device) || (status & 512))
        device->settings_verified = false;
    if (device->armed && device->output &&
        (!device->settings_verified || fabs(device->voltage) > device->limits.max_voltage + 0.03 ||
         fabs(device->current) > device->limits.max_current + 0.01 ||
         fabs(device->voltage * device->current) > device->limits.max_power + 0.03))
        return false;
    if (device->thermal && device->output &&
        (fabs(device->fan_voltage) > device->fan_mv / 1000.0 + 0.03 ||
         fabs(device->fan_current) > device->fan_ma / 1000.0 + 0.01 ||
         fabs(volts[2]) > 0.03 || fabs(amps[2]) > 0.01))
        return false;
    device->measured_at = now;
    device->next_poll = now + 0.5;
    return true;
}

static bool read_identity(VisaSession *session, char reply[128])
{
    if (!query(session, "*IDN?", reply) || _strnicmp(reply, "ITECH", 5)) return false;
    const char *model = strchr(reply, ',');
    if (!model) return false;
    do { ++model; } while (*model == ' ');
    return !_strnicmp(model, "IT6322A,", 8);
}

bool itech_connect(ItechDevice *device, double now)
{
    if (device->session) return false;
    *device = (ItechDevice){0};
    if (!open_visa(device)) return false;
    if (!read_identity(device->session, device->identity)) {
        abort_session(device, "Ответ на *IDN? не подтвердил модель IT6322A.");
        return false;
    }
    if (!read_state(device, now)) {
        abort_session(device, "Не удалось прочитать состояние IT6322A.");
        return false;
    }
    device->ready = true;
    snprintf(device->message, sizeof(device->message), "IT6322A отвечает через USBTMC.");
    return true;
}

void itech_tick(ItechDevice *device, double now)
{
    if (device->session && now >= device->next_poll && !read_state(device, now))
        abort_session(device, "Состояние источника изменилось или связь прервалась.");
}

bool itech_limits_match(const ItechDevice *device, LabLimits limits)
{
    return limits.max_voltage == device->limits.max_voltage && limits.max_current == device->limits.max_current &&
           limits.max_power == device->limits.max_power;
}

bool itech_can_apply(const ItechDevice *device)
{
    return device->ready && !device->thermal && device->independent && device->other_channels_zero &&
           (!device->output || device->armed);
}

static bool write_pair(ItechDevice *device, int channel, int mv, int ma)
{
    char command[48];
    snprintf(command, sizeof(command), "APPL CH%d,%d.%03d,%d.%03d",
             channel, mv / 1000, mv % 1000, ma / 1000, ma % 1000);
    return send(device->session, command) && read_settings(device) && expected_channels(device) &&
           (channel == 1 ? device->millivolts == mv && device->milliamps == ma
                         : device->fan_mv == mv && device->fan_ma == ma);
}

static bool write_heater(ItechDevice *device, LabSetpoint target)
{
    int old_mv = device->millivolts, old_ma = device->milliamps;
    int low_mv = target.millivolts < old_mv ? target.millivolts : old_mv;
    int low_ma = target.milliamps < old_ma ? target.milliamps : old_ma;
    /* A mixed change uses a pair safe under either envelope. */
    if (device->output && (low_mv != old_mv || low_ma != old_ma) &&
        (low_mv != target.millivolts || low_ma != target.milliamps) &&
        !write_pair(device, 1, low_mv, low_ma)) return false;
    return write_pair(device, 1, target.millivolts, target.milliamps);
}

void itech_apply(ItechDevice *device, LabLimits limits, double now)
{
    LabSetpoint target;
    if (!itech_can_apply(device) || !lab_limit_output(&limits, &target)) return;
    if (!read_state(device, now)) {
        abort_session(device, "Проверка состояния перед записью не прошла.");
        return;
    }
    if (!itech_can_apply(device)) return;
    if (device->output && !itech_limits_match(device, limits)) {
        snprintf(device->message, sizeof(device->message), "Выключите выход перед изменением пределов.");
        return;
    }
    if (!write_heater(device, target)) {
        abort_session(device, "Уставки CH1 не подтверждены обратным чтением.");
        return;
    }
    device->settings_verified = true;
    device->limits = limits;
    snprintf(device->message, sizeof(device->message), "%s", target.limited
             ? "Ограниченные уставки CH1 подтверждены." : "Уставки CH1 подтверждены.");
}

void itech_enable(ItechDevice *device, double now)
{
    if (!itech_can_apply(device) || !device->settings_verified || device->output ||
        !device->millivolts || !device->milliamps) return;
    if (!read_state(device, now)) {
        abort_session(device, "Проверка состояния перед включением не прошла.");
        return;
    }
    if (!itech_can_apply(device) || device->output || !device->settings_verified) return;
    device->armed = true;
    if (!send(device->session, "OUTP 1") || !read_state(device, now) || !device->output)
        abort_session(device, "Включение выхода не подтверждено.");
    else snprintf(device->message, sizeof(device->message), "Общий выход включён.");
}

void itech_disable(ItechDevice *device, double now)
{
    if (!device->ready) return;
    device->armed = true;
    if (!send(device->session, "OUTP 0") || !read_state(device, now) || device->output) {
        abort_session(device, "Выключение выхода не подтверждено.");
        return;
    }
    device->armed = device->settings_verified = false;
    if (device->thermal) {
        device->fan_setpoint.millivolts = 0;
        if (!write_pair(device, 2, 0, device->fan_setpoint.milliamps) ||
            !write_pair(device, 1, 0, device->milliamps)) {
            abort_session(device, "Выход выключен. Установите 0 В на CH1 и CH2 с панели источника.");
            return;
        }
        device->thermal = false;
    }
    snprintf(device->message, sizeof(device->message), "Выход выключен, состояние подтверждено.");
}

bool itech_thermal_start(ItechDevice *device, LabLimits limits, LabSetpoint fan, double now)
{
    LabSetpoint heater;
    limits.voltage = 0;
    if (!itech_can_apply(device) || device->output || !lab_limit_output(&limits, &heater) ||
        !heater.milliamps || fan.millivolts < 0 || fan.millivolts > 30000 ||
        fan.milliamps < 1 || fan.milliamps > 3000) return false;
    if (!read_state(device, now)) {
        abort_session(device, "Не удалось проверить источник перед пуском ПИД.");
        return false;
    }
    if (!itech_can_apply(device) || device->output) return false;
    /* If setup fails after we begin changing channels, attempt a global stop. */
    device->armed = true;
    if (!write_pair(device, 1, 0, heater.milliamps)) {
        abort_session(device, "Начальная уставка CH1 не подтверждена.");
        return false;
    }
    device->thermal = true;
    device->fan_setpoint = fan;
    if (!write_pair(device, 2, fan.millivolts, fan.milliamps) ||
        !read_state(device, now) || device->output || !device->independent ||
        !expected_channels(device) || device->millivolts || device->milliamps != heater.milliamps) {
        abort_session(device, "Уставки теплового опыта не подтверждены. Проверьте выход и уставки с панели.");
        return false;
    }
    device->limits = limits;
    device->settings_verified = true;
    if (!send(device->session, "OUTP 1") || !read_state(device, now) || !device->output) {
        abort_session(device, "Включение выхода для ПИД не подтверждено.");
        return false;
    }
    snprintf(device->message, sizeof(device->message), "ПИД управляет CH1. Напряжение вентилятора задано на CH2.");
    return true;
}

bool itech_thermal_update(ItechDevice *device, double voltage, double now)
{
    LabSetpoint target;
    LabLimits limits = device->limits;
    limits.voltage = voltage;
    if (!device->ready || !device->thermal || !device->output ||
        !lab_limit_output(&limits, &target)) return false;
    if (!read_state(device, now) || !device->output || !device->settings_verified) {
        abort_session(device, "Источник не подтвердил состояние при работе ПИД.");
        return false;
    }
    if ((target.millivolts != device->millivolts || target.milliamps != device->milliamps) &&
        !write_heater(device, target)) {
        abort_session(device, "Уставка ПИД на CH1 не подтверждена.");
        return false;
    }
    return true;
}

void itech_disconnect(ItechDevice *device)
{
    VisaSession *session = device->session;
    if (session) {
        if (device->armed) send(session, "OUTP 0");
        release(session);
    }
    *device = (ItechDevice){0};
}
