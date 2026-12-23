#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "instrument_ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void refresh_ports(InstrumentState *s)
{
    s->port_count = akip_device_ports(s->ports, s->port_labels);
    bool meter_present = false, source_present = false;
    for (int i = 0; i < s->port_count; ++i) {
        meter_present |= !strcmp(s->port, s->ports[i]);
        source_present |= !strcmp(s->source_port, s->ports[i]);
    }
    if (!meter_present && !s->device.transport) s->port[0] = 0;
    if (!source_present && !s->source.port) s->source_port[0] = 0;
    int candidate = -1;
    for (int i = 0; i < s->port_count; ++i) {
        if (!strstr(s->port_labels[i], "CP210x")) continue;
        if (candidate >= 0) { candidate = -1; break; }
        candidate = i;
    }
    if (candidate >= 0 && !s->port[0] && !s->device.transport)
        snprintf(s->port, sizeof(s->port), "%s", s->ports[candidate]);
    if (s->port_count == 2 && s->port[0] && !s->source_port[0]) {
        for (int i = 0; i < s->port_count; ++i)
            if (strcmp(s->port, s->ports[i])) snprintf(s->source_port, sizeof(s->source_port), "%s", s->ports[i]);
    }
}

void instrument_ui_style(void)
{
    ImGuiStyle *style = igGetStyle();
    style->WindowPadding = (ImVec2){20, 17};
    style->FramePadding = (ImVec2){10, 7};
    style->ItemSpacing = (ImVec2){10, 9};
    style->ChildRounding = 14;
    style->FrameRounding = 7;
    style->TabRounding = 8;
    style->ChildBorderSize = 1;
    style->Colors[ImGuiCol_WindowBg] = (ImVec4){0.055f, 0.075f, 0.10f, 1};
    style->Colors[ImGuiCol_ChildBg] = (ImVec4){0.085f, 0.115f, 0.15f, 1};
    style->Colors[ImGuiCol_Border] = (ImVec4){0.19f, 0.25f, 0.32f, 0.75f};
    style->Colors[ImGuiCol_Text] = (ImVec4){0.90f, 0.94f, 0.98f, 1};
    style->Colors[ImGuiCol_TextDisabled] = (ImVec4){0.61f, 0.70f, 0.78f, 1};
    style->Colors[ImGuiCol_FrameBg] = (ImVec4){0.13f, 0.18f, 0.24f, 1};
    style->Colors[ImGuiCol_Button] = (ImVec4){0.16f, 0.30f, 0.44f, 1};
    style->Colors[ImGuiCol_PlotLines] = (ImVec4){0.42f, 0.77f, 0.97f, 1};
}

void instrument_ui_init(InstrumentState *s)
{
    memset(s, 0, sizeof(*s));
    akip_device_init(&s->device);
    refresh_ports(s);
    snprintf(s->export_path, sizeof(s->export_path), "measurement_history.csv");
    snprintf(s->trace_path, sizeof(s->trace_path), "thermal_experiment.csv");
    s->auto_scroll = true;
    s->demo_limits = (LabLimits){22, 1.6, 24, 2, 32};
    s->target = 45;
    s->fan_max = 6;
    lab_model_reset(&s->model);
}

bool instrument_ui_card(const char *id)
{
    return igBeginChild_Str(id, (ImVec2){0, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                            ImGuiWindowFlags_NoScrollbar);
}

void instrument_ui_port_picker(const InstrumentState *s, const char *id, char port[16], const char *exclude)
{
    igSetNextItemWidth(340);
    const char *preview = port[0] ? port : "Выберите COM-порт";
    for (int i = 0; i < s->port_count; ++i)
        if (!strcmp(port, s->ports[i])) preview = s->port_labels[i];
    if (igBeginCombo(id, preview, ImGuiComboFlags_None)) {
        for (int i = 0; i < s->port_count; ++i) {
            if (exclude && !strcmp(s->ports[i], exclude)) continue;
            bool selected = !strcmp(port, s->ports[i]);
            if (igSelectable_Bool(s->port_labels[i], selected, 0, (ImVec2){0, 0}))
                snprintf(port, 16, "%s", s->ports[i]);
            if (selected) igSetItemDefaultFocus();
        }
        if (s->port_count <= 0) igTextDisabled("Порты не найдены");
        igEndCombo();
    }
}

static const float poll_steps[] = {0.40f, 0.25f, 0.15f, 0.10f, 0.075f, AKIP_MIN_POLL_INTERVAL};

static void finish_poll_test(InstrumentState *s)
{
    PollTest *test = &s->poll_test;
    s->device.interval = test->saved_interval;
    akip_device_stop(&s->device);
    test->active = false;
}

static void start_poll_stage(InstrumentState *s, double now)
{
    PollTest *test = &s->poll_test;
    AkipDevice *d = &s->device;
    d->interval = poll_steps[test->stage];
    d->next_read = now + d->interval;
    test->received = d->received;
    test->missed = d->missed;
    test->rejected = d->rejected;
    test->started = now;
}

void instrument_ui_tick(InstrumentState *s, double now)
{
    AkipDevice *d = &s->device;
    PollTest *test = &s->poll_test;
    if (test->active) {
        unsigned count = d->received - test->received;
        if (count == 1) test->first = d->last_read_time;
        bool failed = !d->acquiring || d->missed != test->missed ||
                      d->rejected != test->rejected || now - test->started > 9;
        if (count >= 18 || failed) {
            if (!failed) {
                double period = (d->last_read_time - test->first) / (count - 1);
                if (period <= d->interval * 1.25 + 0.015)
                    test->best_period = test->best_period > 0 ? fmin(period, test->best_period) : period;
            }
            if (!d->acquiring || ++test->stage == sizeof(poll_steps) / sizeof(poll_steps[0])) {
                if (test->best_period > 0) {
                    snprintf(test->result, sizeof(test->result), "Измерено %.3f с  /  %.2f Гц", test->best_period, 1 / test->best_period);
                } else {
                    snprintf(test->result, sizeof(test->result), "Устойчивого шага в этом прогоне нет");
                }
                finish_poll_test(s);
            } else {
                if (d->pending_command == AKIP_COMMAND_NONE) start_poll_stage(s, now);
                else --test->stage;
            }
        }
    }
    lab_ui_tick(s, now);
}

static AkipSample sample_at(const AkipDevice *d, size_t index)
{
    return d->history[(d->history_start + index) % AKIP_HISTORY];
}

static void copy_diagnostics(const InstrumentState *s)
{
    const AkipDevice *d = &s->device;
    char text[18000];
    int offset = snprintf(text, sizeof(text),
        "AKIP-2205 / DMMVIEW_G\nPort: %s; 9600 8N1; ending: %s\nStatus: %s\n"
        "Measurements: %u; RX bytes: %llu; rejected: %u\nTX: %s\nRX: %s\n",
        s->port, d->cr_only ? "CR" : "CRLF", d->status,
        d->received, d->received_bytes, d->rejected, d->tx_hex, d->rx_hex);
    for (size_t i = 0; i < d->log_count && offset > 0 && (size_t)offset < sizeof(text); ++i)
        offset += snprintf(text + offset, sizeof(text) - (size_t)offset, "%s\n",
                           d->log[(d->log_start + i) % AKIP_LOG_LINES]);
    igSetClipboardText(text);
}

static void measurement_history(AkipDevice *d)
{
    const int window_seconds = 30;
    igSeparatorText("График измерений");
    igText("Последние %d с · %s", window_seconds,
           d->history_unit[0] ? d->history_unit : "единица появится после отсчёта");
    if (igBeginChild_Str("history", (ImVec2){0, 190}, ImGuiChildFlags_Borders, 0)) {
        ImVec2 origin = igGetCursorScreenPos(), size = igGetContentRegionAvail();
        ImVec2 top = {origin.x + 76, origin.y + 16};
        ImVec2 bottom = {origin.x + size.x - 14, origin.y + size.y - 30};
        ImDrawList *draw = igGetWindowDrawList();
        ImDrawList_AddLine(draw, top, (ImVec2){top.x, bottom.y}, 0xFF777777u, 1);
        ImDrawList_AddLine(draw, (ImVec2){top.x, bottom.y}, bottom, 0xFF777777u, 1);
        const double end = d->history_count ? sample_at(d, d->history_count - 1).time : 0;
        const double start = end - window_seconds;
        size_t first_visible = 0;
        while (first_visible < d->history_count && sample_at(d, first_visible).time < start)
            ++first_visible;
        for (int tick = 0; tick <= 3; ++tick) {
            const float x = top.x + (bottom.x - top.x) * (float)tick / 3;
            char label[16];
            snprintf(label, sizeof(label), "%d с", (tick - 3) * window_seconds / 3);
            float label_width = igCalcTextSize(label, NULL, false, 0).x;
            ImDrawList_AddLine(draw, (ImVec2){x, bottom.y}, (ImVec2){x, bottom.y + 4}, 0xFF777777u, 1);
            ImDrawList_AddText_Vec2(draw, (ImVec2){x - label_width / 2, bottom.y + 6}, 0xFFCCCCCCu, label, NULL);
        }
        size_t valid = 0;
        double min = 0, max = 0;
        for (size_t i = first_visible; i < d->history_count; ++i) {
            AkipSample sample = sample_at(d, i);
            if (!sample.valid) continue;
            if (!valid || sample.value < min) min = sample.value;
            if (!valid || sample.value > max) max = sample.value;
            ++valid;
        }
        if (!valid) {
            igTextDisabled("Ожидание числовых отсчётов");
        } else if (bottom.x > top.x && bottom.y > top.y) {
            double span = max - min;
            double pad = span > 0 ? span * 0.1 : (min < 0 ? -min : min) * 0.01 + 1e-9;
            min -= pad; max += pad;
            bool previous_valid = false;
            ImVec2 previous = {0, 0};
            ImDrawList_PushClipRect(draw, top, bottom, true);
            for (size_t i = first_visible; i < d->history_count; ++i) {
                AkipSample sample = sample_at(d, i);
                if (!sample.valid) { previous_valid = false; continue; }
                ImVec2 point = {
                    top.x + (float)((sample.time - start) / window_seconds) * (bottom.x - top.x),
                    bottom.y - (float)((sample.value - min) / (max - min)) * (bottom.y - top.y)
                };
                if (previous_valid) ImDrawList_AddLine(draw, previous, point, 0xFFF7C46Bu, 1.5f);
                ImDrawList_AddRectFilled(draw, (ImVec2){point.x - 2, point.y - 2},
                                        (ImVec2){point.x + 2, point.y + 2}, 0xFFF7C46Bu, 0, 0);
                previous = point; previous_valid = true;
            }
            ImDrawList_PopClipRect(draw);
            char label[48];
            snprintf(label, sizeof(label), "%.5g", max);
            ImDrawList_AddText_Vec2(draw, (ImVec2){origin.x, top.y}, 0xFFCCCCCCu, label, NULL);
            snprintf(label, sizeof(label), "%.5g", min);
            ImDrawList_AddText_Vec2(draw, (ImVec2){origin.x, bottom.y - 12}, 0xFFCCCCCCu, label, NULL);
        }
        igDummy(size);
    }
    igEndChild();
    if (igButton("Очистить график", (ImVec2){0, 0})) akip_device_clear_history(d);
}

static bool begin_instrument_view(const char *title)
{
    ImGuiViewport *viewport = igGetMainViewport();
    igSetNextWindowPos(viewport->WorkPos, ImGuiCond_Always, (ImVec2){0, 0});
    igSetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    return igBegin(title, NULL, flags);
}

void instrument_ui_draw_comparison(AkipDevice *d, const char *port, double now)
{
    if (begin_instrument_view("Display comparison")) {
        igTextDisabled("%s  |  %.2f s poll", port, (double)d->interval);
        igSpacing();

        char display[48] = "--";
        if (d->has_reading && d->acquiring && !d->timeouts) {
            /* Keep the display digits and decimal point received from the meter. */
            snprintf(display, sizeof(display), "%s %s",
                     d->reading.overload ? "OL" : d->reading.value[0], d->reading.unit);
        }
        igPushFont(NULL, 44.0f);
        float remaining = igGetContentRegionAvail().x - igCalcTextSize(display, NULL, false, 0).x;
        if (remaining > 0) igSetCursorPosX(igGetCursorPos().x + remaining * 0.5f);
        igTextUnformatted(display, NULL);
        igPopFont();

        if (d->has_reading)
            igTextDisabled("%s  |  %u readings  |  Updated %.1f s ago",
                           d->reading.mode, d->received, now - d->last_read_time);
        if (!d->acquiring || d->timeouts || !d->has_reading)
            igTextWrapped("%s", d->status);
        if (!d->acquiring && d->connection != AKIP_CONNECTING && igButton("Retry", (ImVec2){0, 0})) {
            if (d->connection == AKIP_ONLINE) akip_device_start(d, now);
            else akip_device_connect(d, port, false, now);
        }
    }
    igEnd();
}

static void draw_meter(InstrumentState *s, double now)
{
    AkipDevice *d = &s->device;
    if (instrument_ui_card("meter_connection")) {
        igTextUnformatted("АКИП-2205", NULL);
        if (d->connection == AKIP_ONLINE)
            igTextColored((ImVec4){0.50f, 0.86f, 0.73f, 1}, "%s · Связь подтверждена по DMMVIEW_G", s->port);
        else if (d->connection == AKIP_CONNECTING)
            igTextDisabled("%s · Запрос связи", s->port);
        else igTextDisabled("Подключите штатный USB-кабель и включите мультиметр.");
        igBeginDisabled(d->transport != NULL);
        instrument_ui_port_picker(s, "##dmm-port", s->port, s->source.port ? s->source_port : NULL);
        igSameLine(0, -1);
        igBeginDisabled(!s->port[0] || (s->source.port && !strcmp(s->port, s->source_port)));
        if (igButton("Подключить##meter", (ImVec2){0, 0}))
            akip_device_connect(d, s->port, s->terminator_index == 1, now);
        igEndDisabled();
        igEndDisabled();
        if (d->transport) {
            igSameLine(0, -1);
            if (igButton("Отключить##meter", (ImVec2){0, 0})) {
                thermal_stop(&s->thermal, &s->itech, &s->trace, now, "ПИД остановлен: мультиметр отключён.");
                akip_device_disconnect(d);
            }
        }
        if (d->connection == AKIP_ERROR || d->timeouts) igTextWrapped("%s", d->status);
    }
    igEndChild();

    if (instrument_ui_card("meter_reading")) {
        igTextDisabled("Основной дисплей прибора");
        bool fresh = d->has_reading && d->connection == AKIP_ONLINE && !d->timeouts;
        igPushFont(NULL, 47);
        igText("%s", fresh ? (d->reading.overload ? "OL" : d->reading.value[0]) : "—");
        igPopFont();
        if (fresh && !d->reading.overload) {
            igSameLine(0, 14);
            igText("%s", d->reading.unit);
        }
        if (fresh) igTextDisabled("%s · %u отсчётов · %.1f с назад", d->reading.mode, d->received, now - d->last_read_time);
        else igTextDisabled("Выберите R, T, U или I на приборе и запустите измерение.");
        igBeginDisabled(d->connection != AKIP_ONLINE || d->pending_command != AKIP_COMMAND_NONE || d->acquiring);
        if (igButton("Один отсчёт", (ImVec2){0, 0})) akip_device_read_once(d, now);
        igEndDisabled();
        igSameLine(0, -1);
        if (d->acquiring) {
            if (igButton("Остановить", (ImVec2){0, 0})) {
                thermal_stop(&s->thermal, &s->itech, &s->trace, now, "ПИД остановлен: опрос мультиметра завершён.");
                if (s->poll_test.active) finish_poll_test(s);
                else akip_device_stop(d);
            }
        } else {
            igBeginDisabled(d->connection != AKIP_ONLINE || d->pending_command != AKIP_COMMAND_NONE);
            if (igButton("Начать опрос", (ImVec2){0, 0})) akip_device_start(d, now);
            igEndDisabled();
        }
        const char *units[] = {"Не выбрана", "°C", "°F"};
        igSetNextItemWidth(135);
        int unit = d->temperature_unit;
        igBeginDisabled(s->trace.recording && !s->trace.simulated);
        if (igCombo_Str_arr("Единица T на дисплее", &unit, units, 3, -1))
            akip_device_set_temperature_unit(d, unit);
        igEndDisabled();
    }
    igEndChild();

    if (instrument_ui_card("meter_history")) {
        igBeginDisabled(s->poll_test.active || s->thermal.running);
        igSetNextItemWidth(200);
        igSliderFloat("Шаг опроса", &d->interval, AKIP_MIN_POLL_INTERVAL, 5.0f, "%.3f s", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        igEndDisabled();
        igSameLine(0, -1);
        igBeginDisabled(d->connection != AKIP_ONLINE || d->pending_command != AKIP_COMMAND_NONE || d->acquiring);
        if (igButton("Проверить минимальный шаг", (ImVec2){0, 0})) {
            s->poll_test = (PollTest){.active = true, .saved_interval = d->interval};
            akip_device_start(d, now);
            start_poll_stage(s, now);
        }
        igEndDisabled();
        if (s->poll_test.active) igTextDisabled("Проверяется шаг %.3f с · этап %u из 6", (double)d->interval, s->poll_test.stage + 1);
        if (s->poll_test.result[0]) igTextUnformatted(s->poll_test.result, NULL);
        measurement_history(d);
        igSetNextItemWidth(260);
        igInputText("##meter-csv", s->export_path, sizeof(s->export_path), 0, NULL, NULL);
        igSameLine(0, -1);
        igBeginDisabled(!d->history_count || !s->export_path[0]);
        if (igButton("Сохранить CSV##meter", (ImVec2){0, 0}))
            snprintf(s->export_message, sizeof(s->export_message), "%s", akip_device_export(d, s->export_path)
                     ? "CSV сохранён" : "Выберите новое имя и доступную папку");
        igEndDisabled();
        if (s->export_message[0]) igTextDisabled("%s", s->export_message);
    }
    igEndChild();

    if (igCollapsingHeader_TreeNodeFlags("Диагностика мультиметра", 0)) {
        const char *endings[] = {"CRLF", "CR"};
        igSetNextItemWidth(120);
        igBeginDisabled(d->transport != NULL);
        igCombo_Str_arr("Окончание команды", &s->terminator_index, endings, 2, -1);
        igEndDisabled();
        igTextWrapped("%s", d->status);
        igText("RX: %llu байт  ·  Пропуски: %u  ·  Ошибочные кадры: %u",
               d->received_bytes, d->missed, d->rejected);
        if (igButton("Копировать журнал", (ImVec2){0, 0})) copy_diagnostics(s);
        igSameLine(0, -1);
        igBeginDisabled(d->connection != AKIP_ONLINE || d->pending_command || d->acquiring);
        if (igButton("Сброс прибора…", (ImVec2){0, 0})) igOpenPopup_Str("Сброс мультиметра", 0);
        igEndDisabled();
        if (igBeginPopupModal("Сброс мультиметра", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
            igTextUnformatted("Снимите щупы с нагрузки. Сброс очистит график.", NULL);
            if (igButton("Отправить RST", (ImVec2){0, 0})) {
                akip_device_reset(d, now);
                igCloseCurrentPopup();
            }
            igSameLine(0, -1);
            if (igButton("Отмена", (ImVec2){0, 0})) igCloseCurrentPopup();
            igEndPopup();
        }
        if (igBeginChild_Str("log", (ImVec2){0, 145}, ImGuiChildFlags_Borders, 0)) {
            for (size_t i = 0; i < d->log_count; ++i)
                igTextWrapped("%s", d->log[(d->log_start + i) % AKIP_LOG_LINES]);
            if (s->auto_scroll) igSetScrollHereY(1.0f);
        }
        igEndChild();
    }
}

void instrument_ui_draw(InstrumentState *s, double now)
{
    if (begin_instrument_view("Лабораторный стенд")) {
        igPushFont(NULL, 31);
        igTextUnformatted("Лабораторный стенд", NULL);
        igPopFont();
        igSameLine(0, 24);
        if (igButton("Обновить USB-порты", (ImVec2){0, 0})) refresh_ports(s);
        if (s->thermal.running) {
            if (igButton("Остановить ПИД и выключить выход", (ImVec2){0, 0}))
                thermal_stop(&s->thermal, &s->itech, &s->trace, now, "ПИД остановлен оператором. Можно сохранить CSV.");
        }
        if (s->thermal.message) {
            igTextWrapped("%s", s->thermal.message);
            if (s->itech.fault) igTextWrapped("%s", s->itech.message);
            if (igSmallButton("Скрыть сообщение##thermal")) s->thermal.message = NULL;
        }
        bool body_visible = igBeginChild_Str("instrument_tabs", (ImVec2){0, 0}, 0, ImGuiWindowFlags_NoBackground);
        if (body_visible && igBeginTabBar("instruments", 0)) {
            if (igBeginTabItem("Начало работы", NULL, 0)) {
                if (instrument_ui_card("setup")) {
                    igTextUnformatted("1. Подключите приборы по USB и включите питание.", NULL);
                    igTextWrapped("Для мультиметра используйте штатный кабель и заземлённый ПК. Для источника подключите задний USB и оставьте выход выключенным.");
                    igSpacing();
                    igTextUnformatted("2. Найдите приборы на вкладках «Мультиметр» и «Источник».", NULL);
                    igTextWrapped("Для АКИП-1142/1 нажмите «Найти и подключить» на вкладке «Источник». Для мультиметра выберите COM-порт кабеля CP210x.");
                    igSpacing();
                    igTextUnformatted("3. Проверьте показания и переходите к опыту.", NULL);
                    igTextWrapped("Сверьте цифры и единицы с дисплеем. Выберите «Тепловой опыт» для модели, записи температуры или ПИД на реальном стенде. Согласуйте схему и пределы с преподавателем.");
                    igSeparator();
                    igTextDisabled("COM-порты в Windows: %d", s->port_count > 0 ? s->port_count : 0);
                    for (int i = 0; i < s->port_count; ++i) igBulletText("%s", s->port_labels[i]);
                }
                igEndChild();
                igEndTabItem();
            }
            if (igBeginTabItem("Мультиметр", NULL, 0)) {
                draw_meter(s, now);
                igEndTabItem();
            }
            ImGuiTabItemFlags source_flags = s->open_source ? ImGuiTabItemFlags_SetSelected : 0;
            if (igBeginTabItem("Источник", NULL, source_flags)) {
                lab_ui_draw_source(s, now);
                igEndTabItem();
            }
            s->open_source = false;
            ImGuiTabItemFlags experiment_flags = s->open_demo ? ImGuiTabItemFlags_SetSelected : 0;
            if (igBeginTabItem("Тепловой опыт", NULL, experiment_flags)) {
                lab_ui_draw_experiment(s, now);
                igEndTabItem();
            }
            s->open_demo = false;
            igEndTabBar();
        }
        igEndChild();
    }
    igEnd();
}
