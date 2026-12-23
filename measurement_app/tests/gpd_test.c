#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int failures, millivolts, milliamps, output_on, output_off;
static bool running, silent, wrong_id, corrupt_readback;
static unsigned char response[80];
static DWORD response_size;

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)

static HANDLE open_port(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES attrs,
                        DWORD disposition, DWORD flags, HANDLE template_file)
{
    (void)access; (void)share; (void)attrs; (void)disposition; (void)flags; (void)template_file;
    CHECK(!strcmp(path, "\\\\.\\COM8"));
    return (HANDLE)1;
}

static BOOL state(HANDLE port, LPDCB config)
{
    (void)port; (void)config;
    return TRUE;
}

static BOOL fake_timeouts(HANDLE port, LPCOMMTIMEOUTS settings)
{
    (void)port; (void)settings;
    return TRUE;
}

static BOOL purge(HANDLE port, DWORD flags)
{
    (void)port; (void)flags;
    response_size = 0;
    return TRUE;
}

static BOOL clear(HANDLE port, LPDWORD errors, LPCOMSTAT status)
{
    (void)port; (void)status;
    *errors = 0;
    return TRUE;
}

static BOOL close_port(HANDLE port)
{
    (void)port;
    return TRUE;
}

static BOOL fake_read(HANDLE port, LPVOID buffer, DWORD capacity, LPDWORD count, LPOVERLAPPED overlap)
{
    (void)port; (void)overlap;
    CHECK(response_size <= capacity);
    memcpy(buffer, response, response_size);
    *count = response_size;
    response_size = 0;
    return TRUE;
}

static DWORD fake_reply_number(int milli, char unit)
{
    return (DWORD)snprintf((char *)response, sizeof(response), "%d.%03d%c\r\n", milli / 1000, milli % 1000, unit);
}

static BOOL fake_write(HANDLE port, LPCVOID bytes, DWORD count, LPDWORD sent, LPOVERLAPPED overlap)
{
    (void)port; (void)overlap;
    char text[24];
    if (count < 2 || count >= sizeof(text)) return FALSE;
    memcpy(text, bytes, count - 1);
    text[count - 1] = '\0';
    *sent = count;
    int whole, decimal;
    if (!strcmp(text, "OUT0")) {
        ++output_off;
        running = false;
        return TRUE;
    }
    if (!strcmp(text, "OUT1")) {
        ++output_on;
        running = true;
        return TRUE;
    }
    if (silent) return TRUE;
    if (!strcmp(text, "*IDN?")) {
        const char *identity = wrong_id ? "OTHER, UNKNOWN, 0\r\n" : "GW INSTEK, GPD-3303S, SN: TEST, V1.0\r\n";
        response_size = (DWORD)strlen(identity);
        memcpy(response, identity, response_size);
    } else if (!strcmp(text, "STATUS?")) {
        response[0] = (unsigned char)(0x84 | (running ? 32 : 0) | (millivolts > 10000 ? 0 : 1));
        response_size = 1;
    } else if (!strcmp(text, "VOUT1?")) response_size = fake_reply_number(running ? millivolts : 0, 'V');
    else if (!strcmp(text, "IOUT1?")) response_size = fake_reply_number(running ? milliamps / 2 : 0, 'A');
    else if (!strcmp(text, "VSET1?")) response_size = fake_reply_number(millivolts + (corrupt_readback ? 10 : 0), 'V');
    else if (!strcmp(text, "ISET1?")) response_size = fake_reply_number(milliamps, 'A');
    else if (sscanf_s(text, "VSET1:%d.%d", &whole, &decimal) == 2) millivolts = whole * 1000 + decimal;
    else if (sscanf_s(text, "ISET1:%d.%d", &whole, &decimal) == 2) milliamps = whole * 1000 + decimal;
    else CHECK(false);
    if (strchr(text, '?')) CHECK(((const char *)bytes)[count - 1] == '\r');
    else CHECK(((const char *)bytes)[count - 1] == '\n');
    return TRUE;
}

#undef CreateFileA
#define CreateFileA open_port
#define GetCommState state
#define SetCommState state
#define SetCommTimeouts fake_timeouts
#define PurgeComm purge
#define ClearCommError clear
#define ReadFile fake_read
#define WriteFile fake_write
#define CloseHandle close_port
#include "../gpd_device.c"

static double now;

static void pump(GpdDevice *g, double until)
{
    while (now < until) {
        now += 0.01;
        gpd_tick(g, now);
    }
}

int main(void)
{
    GpdDevice source = {0};
    wrong_id = true;
    CHECK(gpd_connect(&source, "COM8", 9600, now));
    pump(&source, 0.1);
    CHECK(source.fault && !source.port && !output_on && !output_off);
    wrong_id = false;
    CHECK(gpd_connect(&source, "COM8", 9600, now));
    pump(&source, 0.2);
    CHECK(source.ready && source.independent && source.cv && !source.output);
    CHECK(!output_on && !output_off);
    gpd_enable(&source, now);
    CHECK(!output_on);
    LabLimits limits = {18, 1, 20, 1, 30};
    gpd_apply(&source, limits, now);
    pump(&source, 0.5);
    CHECK(source.settings_verified && millivolts == 18000 && milliamps == 1000);
    CHECK(!output_on);
    gpd_enable(&source, now);
    pump(&source, 0.75);
    CHECK(output_on == 1 && source.output && !source.cv && source.voltage == 18);
    limits.voltage = 4;
    gpd_apply(&source, limits, now);
    pump(&source, 1.0);
    CHECK(source.settings_verified && source.output && millivolts == 4000);
    silent = true;
    pump(&source, 4.0);
    CHECK(source.fault && output_off == 1 && !running && !source.port);
    silent = false;
    CHECK(gpd_connect(&source, "COM8", 9600, now));
    pump(&source, 4.1);
    corrupt_readback = true;
    gpd_apply(&source, limits, now);
    pump(&source, 4.4);
    CHECK(source.fault && !source.port && output_on == 1 && !running);
    if (!failures) puts("GPD identification, setpoint readback, CV/CC and timeout shutdown passed on the serial emulator.");
    return failures != 0;
}
