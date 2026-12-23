#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "instrument_ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void limits_inputs(LabLimits *limits, bool lock_limits)
{
    igSetNextItemWidth(125);
    igInputDouble("Уставка U, В", &limits->voltage, 0, 0, "%.3f", 0);
    igSetNextItemWidth(125);
    igInputDouble("Уставка тока, А", &limits->current, 0, 0, "%.3f", 0);
    igBeginDisabled(lock_limits);
    igSetNextItemWidth(110);
    igInputDouble("U max, В", &limits->max_voltage, 0, 0, "%.3f", 0);
    igSameLine(0, 18);
    igSetNextItemWidth(110);
    igInputDouble("I max, А", &limits->max_current, 0, 0, "%.3f", 0);
    igSameLine(0, 18);
    igSetNextItemWidth(110);
    igInputDouble("P max, Вт", &limits->max_power, 0, 0, "%.3f", 0);
    igEndDisabled();
}

static void draw_gpd(InstrumentState *s, double now)
{
    GpdDevice *g = &s->source;
    if (instrument_ui_card("source_connection")) {
        igTextUnformatted("Источник GW Instek GPD-X303S", NULL);
        igTextDisabled("Выберите отдельный USB COM-порт источника.");
        if (!s->source_port[0] && (s->port_count <= 0 ||
            (s->port_count == 1 && s->port[0] && !strcmp(s->ports[0], s->port)))) {
            igTextWrapped("COM-порт источника не найден в Windows. Проверьте задний USB-B, кабель и список «Порты (COM и LPT)», затем обновите USB-порты.");
        }
        const char *baud_labels[] = {"9600", "57600", "115200"};
        const unsigned baud_rates[] = {9600, 57600, 115200};
        igBeginDisabled(g->port != NULL);
        instrument_ui_port_picker(s, "##source-port", s->source_port, s->port[0] ? s->port : NULL);
        igSameLine(0, -1);
        igSetNextItemWidth(110);
        igCombo_Str_arr("бод", &s->baud_index, baud_labels, 3, -1);
        igSameLine(0, -1);
        igBeginDisabled(!s->source_port[0] || !strcmp(s->source_port, s->port));
        if (igButton("Подключить##source", (ImVec2){0, 0})) {
            s->wiring_confirmed = s->limits_confirmed = false;
            gpd_connect(g, s->source_port, baud_rates[s->baud_index], now);
        }
        igEndDisabled();
        igEndDisabled();
        if (g->port) {
            igSameLine(0, -1);
            igBeginDisabled(g->armed || g->verify_off);
            if (igButton("Отключить##source", (ImVec2){0, 0})) gpd_disconnect(g);
            igEndDisabled();
        }
        if (g->identity[0]) igTextUnformatted(g->identity, NULL);
        if (g->message[0]) igTextWrapped("%s", g->message);
    }
    igEndChild();

    if (instrument_ui_card("source_values")) {
        igTextDisabled("Измерения CH1");
        igPushFont(NULL, 37);
        if (g->ready) igText("%.3f В    %.3f А    %.3f Вт", g->voltage, g->current, g->voltage * g->current);
        else igTextUnformatted("— В    — А    — Вт", NULL);
        igPopFont();
        if (g->ready) {
            igText("%s · %s", g->output ? (g->cv ? "CV · Стабилизация напряжения" : "CC · Стабилизация тока") : "Выход выключен",
                   g->independent ? "Независимые каналы" : "Связанные каналы");
            igTextDisabled("Уставки прибора %.3f В / %.3f А · данные %.1f с назад",
                           g->millivolts / 1000.0, g->milliamps / 1000.0, now - g->measured_at);
        }
    }
    igEndChild();

    if (instrument_ui_card("source_controls")) {
        igTextUnformatted("Уставки и пределы CH1", NULL);
        igTextWrapped("При выключенном выходе проверьте нагрузку CH1 и освободите остальные выходы. OUT включает сразу все каналы.");
        igBeginDisabled(g->output || g->verify_on || g->verify_off);
        igCheckbox("Нагрузка проверена, остальные выходы свободны", &s->wiring_confirmed);
        igCheckbox("Пределы согласованы для этой нагрузки", &s->limits_confirmed);
        igEndDisabled();
        limits_inputs(&s->limits, g->output || g->verify_on || g->verify_off);
        LabSetpoint preview = {0};
        bool valid = lab_limit_output(&s->limits, &preview);
        if (valid) igText("К передаче %.3f В / %.3f А%s", preview.millivolts / 1000.0,
                          preview.milliamps / 1000.0, preview.limited ? " · с ограничением" : "");
        else igTextDisabled("Введите пределы нагрузки: U max до 30 В, I max до 3 А и положительный P max.");
        bool control = gpd_can_apply(g) && valid && s->limits_confirmed && s->wiring_confirmed &&
                       now - g->measured_at < 2;
        igBeginDisabled(!control);
        if (igButton("Применить уставки", (ImVec2){0, 0})) gpd_apply(g, s->limits, now);
        igEndDisabled();
        igSameLine(0, -1);
        bool matches = preview.millivolts == g->millivolts && preview.milliamps == g->milliamps &&
                       s->limits.max_voltage == g->limits.max_voltage &&
                       s->limits.max_current == g->limits.max_current && s->limits.max_power == g->limits.max_power;
        igBeginDisabled(!control || !matches || !g->settings_verified || g->output ||
                        !preview.millivolts || !preview.milliamps);
        if (igButton("Включить выход", (ImVec2){0, 0})) gpd_enable(g, now);
        igEndDisabled();
        igSameLine(0, -1);
        igBeginDisabled(!g->identified || g->verify_off || (!g->output && !g->armed));
        if (igButton("Выключить выход", (ImVec2){0, 0})) gpd_disable(g, now);
        igEndDisabled();
        if (g->fault) igTextWrapped("При потере связи проверьте выход на передней панели источника.");
    }
    igEndChild();
}

static void draw_itech(InstrumentState *s, double now)
{
    ItechDevice *d = &s->itech;
    if (instrument_ui_card("itech_connection")) {
        igTextUnformatted("АКИП-1142/1 · ITECH IT6322A", NULL);
        igTextDisabled("Подключите задний USB. Программа определяет модель через NI-VISA.");
        if (d->session) {
            igBeginDisabled(d->armed);
            if (igButton("Отключить##itech", (ImVec2){0, 0})) itech_disconnect(d);
            igEndDisabled();
        } else if (igButton("Найти и подключить##itech", (ImVec2){0, 0})) {
            s->wiring_confirmed = s->limits_confirmed = false;
            itech_connect(d, now);
        }
        if (d->identity[0]) igTextUnformatted(d->identity, NULL);
        if (d->ready) igTextDisabled("%s", d->address);
        if (d->message[0]) igTextWrapped("%s", d->message);
    }
    igEndChild();
    if (instrument_ui_card("itech_measurement")) {
        igTextDisabled("Измерения CH1");
        igPushFont(NULL, 37);
        if (d->ready) igText("%.3f В    %.3f А    %.3f Вт", d->voltage, d->current, d->voltage * d->current);
        else igTextUnformatted("— В    — А    — Вт", NULL);
        igPopFont();
        if (d->ready) {
            const char *mode = d->mode == ITECH_MODE_CV ? "CV · Стабилизация напряжения" :
                               d->mode == ITECH_MODE_CC ? "CC · Стабилизация тока" : "Режим CH1 не определён";
            igText("%s · %s", d->output ? mode : "Выход выключен",
                   d->independent ? "Независимые каналы" : "Связанные каналы");
            igTextDisabled("Уставки CH1 %.3f В / %.3f А · данные %.1f с назад",
                           d->millivolts / 1000.0, d->milliamps / 1000.0, now - d->measured_at);
        }
    }
    igEndChild();
    if (instrument_ui_card("itech_controls")) {
        if (s->thermal.running) {
            igTextUnformatted("CH1 управляется ПИД, CH2 питает вентилятор.", NULL);
            igText("Фактические CH2: %.3f В / %.3f А", d->fan_voltage, d->fan_current);
            igEndChild();
            return;
        }
        igTextUnformatted("Уставки и пределы CH1", NULL);
        igTextWrapped("При выключенном выходе проверьте нагрузку CH1. Оставьте CH2 и CH3 свободными с уставками 0 В. Выход включается для всех каналов.");
        if (d->ready && !d->independent) igTextWrapped("Выберите независимый режим на панели источника.");
        if (d->ready && !d->other_channels_zero) igTextWrapped("Выключите выход и установите 0 В на CH2 и CH3 на панели источника.");
        igBeginDisabled(d->output);
        igCheckbox("Нагрузка проверена, остальные выходы свободны", &s->wiring_confirmed);
        igCheckbox("Пределы согласованы для этой нагрузки", &s->limits_confirmed);
        igEndDisabled();
        limits_inputs(&s->limits, d->output);
        LabSetpoint preview = {0};
        bool valid = lab_limit_output(&s->limits, &preview);
        if (valid) igText("К передаче %.3f В / %.3f А%s", preview.millivolts / 1000.0,
                          preview.milliamps / 1000.0, preview.limited ? " · с ограничением" : "");
        else igTextDisabled("Введите пределы нагрузки: U max до 30 В, I max до 3 А и положительный P max.");
        bool control = itech_can_apply(d) && valid && s->limits_confirmed && s->wiring_confirmed &&
                       now - d->measured_at < 2;
        igBeginDisabled(!control);
        if (igButton("Применить уставки##itech", (ImVec2){0, 0})) itech_apply(d, s->limits, now);
        igEndDisabled();
        igSameLine(0, -1);
        bool matches = preview.millivolts == d->millivolts && preview.milliamps == d->milliamps &&
                       itech_limits_match(d, s->limits);
        igBeginDisabled(!control || !matches || !d->settings_verified || d->output ||
                        !preview.millivolts || !preview.milliamps);
        if (igButton("Включить выход##itech", (ImVec2){0, 0})) itech_enable(d, now);
        igEndDisabled();
        igSameLine(0, -1);
        igBeginDisabled(!d->ready || (!d->output && !d->armed));
        if (igButton("Выключить выход##itech", (ImVec2){0, 0})) itech_disable(d, now);
        igEndDisabled();
    }
    igEndChild();
}

static void source_plot(const InstrumentState *s, double now, bool current)
{
    igTextUnformatted(current ? "Ток CH1, А" : "Напряжение CH1, В", NULL);
    ImVec2 origin = igGetCursorScreenPos();
    ImVec2 size = {igGetContentRegionAvail().x, 108};
    ImVec2 start = {origin.x + 70, origin.y + 8};
    ImVec2 end = {origin.x + size.x - 12, origin.y + size.y - 22};
    double left = now - 30;
    double min = 0, max = 0;
    for (unsigned i = 0; i < s->source_history_count; ++i) {
        SourceSample p = s->source_history[(s->source_history_start + i) % SOURCE_HISTORY];
        if (p.time < left) continue;
        double value = current ? p.current : p.voltage;
        min = fmin(min, value);
        max = fmax(max, value);
    }
    double pad = fmax(0.001, (max - min) * 0.08);
    max += pad;
    min -= pad;
    ImDrawList *draw = igGetWindowDrawList();
    ImDrawList_AddLine(draw, start, (ImVec2){start.x, end.y}, 0xFF526479u, 1);
    ImDrawList_AddLine(draw, (ImVec2){start.x, end.y}, end, 0xFF526479u, 1);
    ImVec2 last = {0, 0};
    double last_time = left;
    bool valid = false;
    for (unsigned i = 0; i < s->source_history_count; ++i) {
        SourceSample p = s->source_history[(s->source_history_start + i) % SOURCE_HISTORY];
        if (p.time < left) continue;
        ImVec2 point = {start.x + (float)((p.time - left) / 30) * (end.x - start.x),
                        end.y - (float)(((current ? p.current : p.voltage) - min) / (max - min)) * (end.y - start.y)};
        ImU32 color = p.mode == ITECH_MODE_CC ? 0xFF6CAAFFu :
                      p.mode == ITECH_MODE_CV ? 0xFFF7C46Bu : 0xFF9A8B83u;
        if (valid && p.time - last_time <= 2) ImDrawList_AddLine(draw, last, point, color, 2);
        else ImDrawList_AddCircleFilled(draw, point, 2, color, 8);
        valid = true;
        last = point;
        last_time = p.time;
    }
    char label[32];
    snprintf(label, sizeof(label), "%.4g", max);
    ImDrawList_AddText_Vec2(draw, origin, 0xFFCBD6E2u, label, NULL);
    snprintf(label, sizeof(label), "%.4g", min);
    ImDrawList_AddText_Vec2(draw, (ImVec2){origin.x, end.y - 10}, 0xFFCBD6E2u, label, NULL);
    ImDrawList_AddText_Vec2(draw, (ImVec2){start.x, end.y + 3}, 0xFFCBD6E2u, "-30 s", NULL);
    ImDrawList_AddText_Vec2(draw, (ImVec2){end.x - 16, end.y + 3}, 0xFFCBD6E2u, "0 s", NULL);
    igDummy(size);
}

void lab_ui_draw_source(InstrumentState *s, double now)
{
    const char *models[] = {"АКИП-1142/1 / ITECH IT6322A · USBTMC", "GW Instek GPD-X303S · COM"};
    igSetNextItemWidth(375);
    igBeginDisabled(s->source.port || s->itech.session);
    if (igCombo_Str_arr("Тип подключения", &s->source_kind, models, 2, -1)) {
        s->wiring_confirmed = s->limits_confirmed = false;
        s->source_history_start = s->source_history_count = 0;
    }
    igEndDisabled();
    if (s->source_kind == 0) draw_itech(s, now);
    else draw_gpd(s, now);
    if (s->source_history_count && instrument_ui_card("source_history")) {
        igTextColored((ImVec4){0.42f, 0.77f, 0.97f, 1}, "CV · напряжение");
        igSameLine(0, 18);
        igTextColored((ImVec4){1, 0.67f, 0.42f, 1}, "CC · ток");
        source_plot(s, now, false);
        source_plot(s, now, true);
    }
    if (s->source_history_count) igEndChild();
}

static void remember_source(InstrumentState *s)
{
    const ItechDevice *d = &s->itech;
    const GpdDevice *g = &s->source;
    SourceSample point;
    if (s->source_kind == 0 && d->ready)
        point = (SourceSample){d->measured_at, d->voltage, d->current, d->output ? d->mode : ITECH_MODE_UNKNOWN};
    else if (s->source_kind == 1 && g->ready)
        point = (SourceSample){g->measured_at, g->voltage, g->current,
                               g->output ? (g->cv ? ITECH_MODE_CV : ITECH_MODE_CC) : ITECH_MODE_UNKNOWN};
    else return;
    unsigned index = (s->source_history_start + s->source_history_count) % SOURCE_HISTORY;
    if (s->source_history_count &&
        point.time <= s->source_history[(index + SOURCE_HISTORY - 1) % SOURCE_HISTORY].time) return;
    s->source_history[index] = point;
    if (s->source_history_count == SOURCE_HISTORY)
        s->source_history_start = (s->source_history_start + 1) % SOURCE_HISTORY;
    else ++s->source_history_count;
}

void lab_ui_tick(InstrumentState *s, double now)
{
    if (s->thermal.running) {
        thermal_tick(&s->thermal, &s->device, &s->itech, &s->trace, now);
        /* Poll also between temperature updates, while both settings can be checked. */
        itech_tick(&s->itech, now);
        remember_source(s);
        if (s->thermal.running && (!s->itech.ready || !s->itech.output))
            thermal_tick(&s->thermal, &s->device, &s->itech, &s->trace, now);
        return;
    }
    gpd_tick(&s->source, now);
    itech_tick(&s->itech, now);
    remember_source(s);
    double dt = now - s->model_at;
    s->model_at = now;
    lab_model_step(&s->model, s->demo_limits, s->demo_output, s->demo_pid, s->target, s->fan, dt);

    LabTrace *trace = &s->trace;
    if (!trace->recording) return;
    if (trace->simulated) {
        if (now < s->next_record) return;
        LabModel *m = &s->model;
        lab_trace_add(trace, (LabTracePoint){.time = now, .temperature = m->temperature,
            .resistance = m->resistance, .voltage = m->voltage, .current = m->current,
            .target = s->target, .fan = s->fan, .fan_max = s->fan_max, .has_resistance = true});
        s->next_record = now + 0.25;
    } else {
        AkipDevice *d = &s->device;
        if (s->fan > s->fan_max || !d->acquiring || d->connection != AKIP_ONLINE) {
            trace->recording = false;
            snprintf(s->trace_message, sizeof(s->trace_message), "%s", s->fan > s->fan_max
                     ? "Запись остановлена: напряжение вентилятора выше введённого предела."
                     : "Запись остановлена: опрос мультиметра завершён.");
            return;
        }
        if (d->received == s->trace_received) return;
        s->trace_received = d->received;
        AkipReading *r = &d->reading;
        if ((r->function != 6 && r->function != 10) || !r->numeric) {
            trace->recording = false;
            snprintf(s->trace_message, sizeof(s->trace_message), "Запись остановлена: требуется корректное показание температуры.");
            return;
        }
        lab_trace_add(trace, (LabTracePoint){.time = d->last_read_time, .temperature = r->si_value,
                      .resistance = r->rtd_resistance, .fan = s->fan, .fan_max = s->fan_max,
                      .has_resistance = r->rtd_resistance_valid});
    }
    if (trace->count == LAB_TRACE_CAPACITY) {
        trace->recording = false;
        snprintf(s->trace_message, sizeof(s->trace_message), "Запись заполнена. Сохраните CSV.");
    }
}

static void trace_plot(const LabTrace *trace, const char *label, bool resistance)
{
    igTextUnformatted(label, NULL);
    ImVec2 origin = igGetCursorScreenPos();
    ImVec2 size = {igGetContentRegionAvail().x, 120};
    ImVec2 start = {origin.x + 75, origin.y + 10};
    ImVec2 end = {origin.x + size.x - 12, origin.y + size.y - 22};
    bool have_range = false;
    double min = 0, max = 0;
    for (unsigned i = 0; i < trace->count; ++i) {
        LabTracePoint p = lab_trace_at(trace, i);
        if (resistance && !p.has_resistance) continue;
        double value = resistance ? p.resistance : p.temperature;
        min = have_range ? fmin(min, value) : value;
        max = have_range ? fmax(max, value) : value;
        have_range = true;
    }
    if (!have_range || end.x <= start.x) {
        igTextDisabled("Ожидание данных записи");
        return;
    }
    double pad = fmax((max - min) * 0.08, 0.001);
    min -= pad;
    max += pad;
    ImDrawList *draw = igGetWindowDrawList();
    ImDrawList_AddLine(draw, start, (ImVec2){start.x, end.y}, 0xFF526479u, 1);
    ImDrawList_AddLine(draw, (ImVec2){start.x, end.y}, end, 0xFF526479u, 1);
    double duration = fmax(lab_trace_at(trace, trace->count - 1).time - trace->start, 0.001);
    ImVec2 previous = {0, 0};
    bool last_valid = false;
    for (unsigned i = 0; i < trace->count; ++i) {
        LabTracePoint p = lab_trace_at(trace, i);
        if (resistance && !p.has_resistance) { last_valid = false; continue; }
        double value = resistance ? p.resistance : p.temperature;
        ImVec2 point = {start.x + (float)((p.time - trace->start) / duration) * (end.x - start.x),
                        end.y - (float)((value - min) / (max - min)) * (end.y - start.y)};
        if (last_valid) ImDrawList_AddLine(draw, previous, point, 0xFFF7C46Bu, 2);
        else ImDrawList_AddCircleFilled(draw, point, 2, 0xFFF7C46Bu, 8);
        previous = point;
        last_valid = true;
    }
    char label_buffer[36];
    snprintf(label_buffer, sizeof(label_buffer), "%.5g", max);
    ImDrawList_AddText_Vec2(draw, origin, 0xFFCBD6E2u, label_buffer, NULL);
    snprintf(label_buffer, sizeof(label_buffer), "%.5g", min);
    ImDrawList_AddText_Vec2(draw, (ImVec2){origin.x, end.y - 12}, 0xFFCBD6E2u, label_buffer, NULL);
    snprintf(label_buffer, sizeof(label_buffer), "0 ... %.1f s", duration);
    ImDrawList_AddText_Vec2(draw, (ImVec2){start.x, end.y + 4}, 0xFFCBD6E2u, label_buffer, NULL);
    igDummy(size);
}

static bool thermal_input(const char *label, double *value)
{
    igSetNextItemWidth(108);
    return igInputDouble(label, value, 0, 0, "%.6g", 0);
}

static void draw_thermal_pid(InstrumentState *s, double now)
{
    ThermalSettings *settings = &s->thermal_settings;
    ItechDevice *source = &s->itech;
    AkipDevice *meter = &s->device;
    igTextWrapped("При выключенном выходе подготовьте нагреватель на CH1, вентилятор на CH2 и отдельный изолированный датчик на АКИП-2205. Оставьте CH3 свободным. Перед пуском проверьте независимое отключение нагрева.");
    igTextWrapped("На мультиметре выберите T, в программе подтвердите единицу и запустите опрос с шагом до 0,5 с. Для одновременного графика T и RT используйте RTD.");
    if (source->ready)
        igText("IT6322A · %s", source->output ? "выход включён" : "выход выключен");
    else igTextDisabled("Подключите IT6322A на вкладке «Источник».");
    if (meter->has_reading && meter->connection == AKIP_ONLINE && meter->acquiring &&
        !meter->timeouts && meter->temperature_unit && meter->reading.numeric &&
        (meter->reading.function == 6 || meter->reading.function == 10) &&
        now - meter->last_read_time <= 1.5)
        igText("АКИП-2205 · %.2f °C", meter->reading.si_value);
    else igTextDisabled("Ожидание свежих отсчётов температуры от АКИП-2205.");
    if (s->thermal.running) {
        igText("Цель %.2f °C · осталось %.0f с", settings->target, fmax(0, s->thermal.stop_at - now));
        if (source->ready) {
            igText("CH1 · %.3f В    %.3f А    %.3f Вт", source->voltage, source->current, source->voltage * source->current);
            igText("CH2 · %.3f В    %.3f А", source->fan_voltage, source->fan_current);
        }
        return;
    }

    igSeparatorText("Пределы нагревателя CH1");
    bool edited = thermal_input("U max, В", &settings->heater.max_voltage);
    igSameLine(0, 16);
    edited |= thermal_input("I max, А", &settings->heater.max_current);
    igSameLine(0, 16);
    edited |= thermal_input("P max, Вт", &settings->heater.max_power);
    edited |= thermal_input("Цель, °C", &settings->target);
    igSameLine(0, 16);
    edited |= thermal_input("Останов при, °C", &settings->trip_temperature);
    edited |= thermal_input("Время, с", &settings->duration);
    igSameLine(0, 16);
    edited |= thermal_input("Макс. рост U, В/с", &settings->rise_rate);
    igSeparatorText("Коэффициенты ПИД");
    edited |= thermal_input("Kp", &settings->kp);
    igSameLine(0, 16);
    edited |= thermal_input("Ki", &settings->ki);
    igSameLine(0, 16);
    edited |= thermal_input("Kd", &settings->kd);
    igSeparatorText("Вентилятор CH2");
    edited |= thermal_input("Уставка, В", &settings->fan_voltage);
    igSameLine(0, 16);
    edited |= thermal_input("Предел, В", &settings->fan_limit);
    igSameLine(0, 16);
    edited |= thermal_input("Предел, А", &settings->fan_current);
    igTextDisabled("Для опыта без вентилятора оставьте уставку CH2 равной 0 В.");
    if (edited) s->thermal_wiring = s->thermal_protection = false;
    igCheckbox("Схема, датчик и пределы проверены преподавателем", &s->thermal_wiring);
    igCheckbox("Независимое отключение нагревателя при перегреве проверено", &s->thermal_protection);
    bool can_start = !s->trace.recording && s->thermal_wiring && s->thermal_protection &&
                     thermal_ready(settings, meter, source, now);
    igBeginDisabled(!can_start);
    if (igButton("Подготовить запуск ПИД…", (ImVec2){0, 0})) igOpenPopup_Str("Запуск ПИД", 0);
    igEndDisabled();
    if (!can_start) igTextWrapped("Для запуска нужны свежая температура ниже предела, допустимые параметры и выключенный выход IT6322A в независимом режиме с 0 В на CH2 и CH3.");
    if (igBeginPopupModal("Запуск ПИД", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        igTextUnformatted("Общий выход источника включится. Нагрев начнётся с 0 В.", NULL);
        if (s->trace.count) igTextUnformatted("Новая запись заменит текущий график.", NULL);
        igBeginDisabled(!can_start);
        if (igButton("Включить выход и запустить ПИД", (ImVec2){0, 0})) {
            s->thermal_wiring = s->thermal_protection = false;
            s->wiring_confirmed = s->limits_confirmed = false;
            s->trace_message[0] = 0;
            thermal_start(&s->thermal, settings, meter, source, &s->trace, now);
            igCloseCurrentPopup();
        }
        igEndDisabled();
        igSameLine(0, -1);
        if (igButton("Отмена", (ImVec2){0, 0})) igCloseCurrentPopup();
        igEndPopup();
    }
}

static void draw_passive_experiment(InstrumentState *s, bool real_trace)
{
    if (!real_trace) {
        igTextDisabled("Модель стенда · без USB-команд");
        limits_inputs(&s->demo_limits, false);
        igCheckbox("Выход модели", &s->demo_output);
        igSameLine(0, -1);
        igCheckbox("ПИД модели", &s->demo_pid);
        igSetNextItemWidth(235);
        igSliderFloat("Цель T, °C", &s->target, 22, 100, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        LabModel *m = &s->model;
        igText("%.2f °C   /   %.3f Ом   /   %.3f В   /   %.3f А   /   %.3f Вт",
               m->temperature, m->resistance, m->voltage, m->current, m->voltage * m->current);
        igTextDisabled("%s%s", s->demo_output ? (m->cc ? "CC" : "CV") : "Выход выключен",
                       m->limited ? " · уставки ограничены" : "");
    } else {
        igTextWrapped("На мультиметре выберите T, подтвердите °C или °F и запустите опрос. В режиме RTD записывается также сопротивление из дополнительного поля.");
        igTextWrapped("Напряжение вентилятора задайте на стенде и внесите сюда для записи.");
    }
    igSetNextItemWidth(130);
    float fan_limit = s->fan_max;
    bool fan_limit_changed = real_trace
        ? igInputFloat("Предел вентилятора, В", &fan_limit, 0, 0, "%.2f", 0)
        : igSliderFloat("Предел вентилятора, В", &fan_limit, 0, 12, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    if (fan_limit_changed) {
        s->fan_max = isfinite(fan_limit) ? fmaxf(0, fan_limit) : 0;
        if (!real_trace) s->fan = fminf(s->fan, s->fan_max);
    }
    igSetNextItemWidth(130);
    float fan_entered = s->fan;
    if (igInputFloat("Напряжение вентилятора, В", &fan_entered, 0, 0, "%.2f", 0)) {
        s->fan = isfinite(fan_entered) ? fmaxf(0, fan_entered) : 0;
        if (!real_trace) s->fan = fminf(s->fan, s->fan_max);
    }
    if (real_trace && s->fan > s->fan_max)
        igTextColored((ImVec4){0.96f, 0.63f, 0.43f, 1}, "Напряжение вентилятора выше введённого предела");
}

void lab_ui_draw_experiment(InstrumentState *s, double now)
{
    bool real_trace = s->experiment_kind == 1;
    if (instrument_ui_card("thermal_setup")) {
        igBeginDisabled(s->trace.recording);
        const char *modes[] = {"Модель стенда", "Запись с мультиметра", "ПИД на стенде · IT6322A"};
        igSetNextItemWidth(280);
        if (igCombo_Str_arr("Режим опыта", &s->experiment_kind, modes, 3, -1)) {
            real_trace = s->experiment_kind == 1;
            s->fan = 0;
            s->fan_max = real_trace ? 0 : 6;
            s->thermal_wiring = s->thermal_protection = false;
        }
        igEndDisabled();
        if (s->experiment_kind == 2) draw_thermal_pid(s, now);
        else draw_passive_experiment(s, real_trace);
    }
    igEndChild();

    if (instrument_ui_card("thermal_record")) {
        AkipDevice *d = &s->device;
        bool live_ready = d->connection == AKIP_ONLINE && d->acquiring && d->has_reading &&
                          (d->reading.function == 6 || d->reading.function == 10) &&
                          d->temperature_unit && d->reading.numeric && !d->timeouts && s->fan <= s->fan_max;
        if (s->experiment_kind == 2) {
            igTextDisabled("Запись запускается и останавливается вместе с ПИД.");
        } else if (s->trace.recording) {
            if (igButton("Остановить запись", (ImVec2){0, 0})) s->trace.recording = false;
        } else {
            igBeginDisabled(real_trace && !live_ready);
            if (igButton("Начать новую запись", (ImVec2){0, 0})) {
                if (s->trace.count) igOpenPopup_Str("Новая запись", 0);
                else {
                    lab_trace_begin(&s->trace, !real_trace, now);
                    s->trace_received = d->received;
                    s->next_record = now;
                    s->trace_message[0] = 0;
                }
            }
            igEndDisabled();
        }
        if (igBeginPopupModal("Новая запись", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
            igTextUnformatted("Новая запись заменит текущий график. Сохраните нужный CSV.", NULL);
            igBeginDisabled(real_trace && !live_ready);
            if (igButton("Заменить график", (ImVec2){0, 0})) {
                lab_trace_begin(&s->trace, !real_trace, now);
                s->trace_received = d->received;
                s->next_record = now;
                s->trace_message[0] = 0;
                igCloseCurrentPopup();
            }
            igEndDisabled();
            igSameLine(0, -1);
            if (igButton("Отмена", (ImVec2){0, 0})) igCloseCurrentPopup();
            igEndPopup();
        }
        if (s->trace.count) {
            igSameLine(0, -1);
            igTextDisabled("%s · %u отсчётов", s->trace.simulated ? "Модель" :
                           s->trace.has_source ? "ПИД на стенде" : "Мультиметр", s->trace.count);
        }
        trace_plot(&s->trace, "Температура T(t), °C", false);
        trace_plot(&s->trace, "Сопротивление RT(t), Ом", true);
        igSetNextItemWidth(265);
        igInputText("##thermal-csv", s->trace_path, sizeof(s->trace_path), 0, NULL, NULL);
        igSameLine(0, -1);
        igBeginDisabled(!s->trace.count || s->trace.recording || !s->trace_path[0]);
        if (igButton("Сохранить CSV##thermal", (ImVec2){0, 0}))
            snprintf(s->trace_message, sizeof(s->trace_message), "%s", lab_trace_export(&s->trace, s->trace_path)
                     ? "CSV сохранён" : "Выберите новое имя и доступную папку");
        igEndDisabled();
        if (s->trace_message[0]) igTextDisabled("%s", s->trace_message);
    }
    igEndChild();
}
