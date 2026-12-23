/**
 * @file ex08_ui_template.c
 * @brief Минимальный шаблон (~120 строк) для быстрого создания UI под СВОЮ лабораторную работу.
 *
 * Как использовать:
 *  1. Скопируйте этот файл (например, в example/my_lab_ui.c).
 *  2. Добавьте свои параметры в enum и в main() (LabUI_AddNumber / LabUI_AddCombo / LabUI_AddButton).
 *  3. Напишите свою формулу обработки считанного блока в функции do_measurement().
 *  4. Скомпилируйте одной командой:
 *     gcc -Wall -Wextra -O2 -Ilibs example/my_lab_ui.c libs/lab_ui.c libs/e502_ctrl.c libs/e502_sim.c \
 *         -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lm -mwindows -o bin/my_lab_ui.exe
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "e502_ctrl.h"
#include "lab_ui.h"

/* 1. Задайте удобные ID для ваших контролов, карточек, графиков и таблицы */
enum {
    ID_CH_COUNT = 1,
    ID_SAMPLE_RATE,
    ID_BLOCK_LEN,
    ID_BTN_ONCE,
    ID_BTN_START,
    ID_BTN_STOP,
    ID_BTN_CSV,

    ID_M_CH0 = 20,
    ID_M_CH1,
    ID_M_RMS,
    ID_M_BLOCK,

    ID_PLOT_MAIN = 40,
    ID_TBL_RESULTS
};

typedef struct {
    E502_StandDevice dev;
    int              meas_num;
} MyLabApp;

/* 2. Функция одного измерения (вызывается по кнопке «Замер» или по таймеру) */
static void do_measurement(LabUI *ui, MyLabApp *app, bool save_to_table) {
    if (!app->dev.is_connected) {
        LabUI_MsgError(ui, "Нет подключения", "Подключите L-Card E-502 на верхней панели.");
        return;
    }

    uint32_t ch_cnt = (uint32_t)(LabUI_GetCombo(ui, ID_CH_COUNT) + 1); /* 1..4 канала */
    double   fs     = LabUI_GetNumber(ui, ID_SAMPLE_RATE, 1000.0);
    uint32_t frames = (uint32_t)LabUI_GetNumber(ui, ID_BLOCK_LEN, 256.0);
    if (frames < 16) frames = 16;
    if (frames > 4096) frames = 4096;

    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count  = ch_cnt;
    for (uint32_t i = 0; i < ch_cnt; i++) req.phy_channels[i] = i;
    req.mode           = X502_LCH_MODE_COMM;
    req.range          = X502_ADC_RANGE_10;
    req.avg            = 1;
    req.sample_rate_hz = fs;
    req.bit_depth      = E502_ADC_BIT_DEPTH;
    req.block_length   = frames;

    if (E502_StandConfigureAcq(&app->dev, &req) != X502_ERR_OK) return;

    double *buf = (double*)malloc((size_t)frames * (size_t)ch_cnt * sizeof(double));
    double *ch  = (double*)malloc((size_t)frames * sizeof(double));
    if (buf && ch) {
        E502_BlockInfo info;
        if (E502_StandReadBlock(&app->dev, buf, frames * ch_cnt, frames, 2000, &info) == X502_ERR_OK) {
            static const uint32_t colors[4] = {
                LABUI_COLOR_BLUE, LABUI_COLOR_RED, LABUI_COLOR_GREEN, LABUI_COLOR_ORANGE
            };
            LabUI_PlotClear(ui, ID_PLOT_MAIN);
            for (uint32_t c = 0; c < info.ch_count && c < 4; c++) {
                char name[32];
                snprintf(name, sizeof(name), "Канал CH%u", c);
                E502_StandExtractChannel(buf, info.frames_read, info.ch_count, c, ch);
                LabUI_PlotSetWaveform(ui, ID_PLOT_MAIN, c, name, ch,
                                      info.frames_read, info.sample_rate_hz, colors[c]);
            }

            /* Обновляем карточки показателей */
            LabUI_SetMetricf(ui, ID_M_CH0,   "%+.4f В", info.current_volts[0]);
            LabUI_SetMetricf(ui, ID_M_CH1,   (info.ch_count > 1) ? "%+.4f В" : "откл.",
                             (info.ch_count > 1) ? info.current_volts[1] : 0.0);
            LabUI_SetMetricf(ui, ID_M_RMS,   "%.4f В",  info.rms_volts[0]);
            LabUI_SetMetricf(ui, ID_M_BLOCK, "%u (%u Б)", info.frames_read, info.raw_bytes);

            if (save_to_table) {
                app->meas_num++;
                char s0[16], s1[32], s2[32], s3[32], s4[32];
                snprintf(s0, sizeof(s0), "%d", app->meas_num);
                snprintf(s1, sizeof(s1), "%.1f", info.sample_rate_hz);
                snprintf(s2, sizeof(s2), "%+.5f", info.current_volts[0]);
                snprintf(s3, sizeof(s3), "%.5f",  info.rms_volts[0]);
                snprintf(s4, sizeof(s4), "%u",    info.frames_read);
                const char *row[5] = { s0, s1, s2, s3, s4 };
                LabUI_TableAddRow(ui, ID_TBL_RESULTS, row, 5);
                LabUI_Logf(ui, "Замер #%d: CH0=%+.4f В, RMS=%.4f В, блок=%u кадров (%u байт).",
                           app->meas_num, info.current_volts[0], info.rms_volts[0],
                           info.frames_read, info.raw_bytes);
            }
        }
    }
    free(buf);
    free(ch);
}

/* 3. Короткие обработчики кнопок и таймера */
static void on_once(LabUI *ui, int id, void *ctx)  { (void)id; do_measurement(ui, (MyLabApp*)ctx, true); }
static void on_tick(LabUI *ui, void *ctx)          { do_measurement(ui, (MyLabApp*)ctx, false); }
static void on_start(LabUI *ui, int id, void *ctx) { (void)id; LabUI_SetTimer(ui, 120, on_tick, ctx); }
static void on_stop(LabUI *ui, int id, void *ctx)  { (void)id; (void)ctx; LabUI_SetTimer(ui, 0, NULL, NULL); }

static void on_export(LabUI *ui, int id, void *ctx) {
    (void)id; (void)ctx;
    char path[512];
    if (LabUI_SaveCsvDialog(ui, "my_lab_results.csv", path, sizeof(path))) {
        if (LabUI_TableExportCsv(ui, ID_TBL_RESULTS, path)) {
            LabUI_Logf(ui, "Сохранено в %s", path);
        }
    }
}

/* 4. Декларативная сборка окна в main() */
int main(void) {
    MyLabApp app;
    memset(&app, 0, sizeof(app));
    E502_StandInitStruct(&app.dev);

    LabUI *ui = LabUI_Create("Шаблон лабораторной работы — L-Card E-502", 1200, 780);
    if (!ui) return 1;

    LabUI_EnableDeviceBar(ui, &app.dev, NULL, NULL);

    LabUI_AddSection(ui, "Настройки сбора");
    static const char *chs[] = { "1 канал (CH0)", "2 канала (CH0..1)", "3 канала (CH0..2)", "4 канала (CH0..3)" };
    LabUI_AddCombo(ui, ID_CH_COUNT, "Число каналов:", chs, 4, 1, NULL, NULL);
    LabUI_AddNumber(ui, ID_SAMPLE_RATE, "Частота, Гц:", 1000.0, 1);
    LabUI_AddNumber(ui, ID_BLOCK_LEN,   "Длина блока:",  256.0, 0);

    LabUI_AddSection(ui, "Управление");
    LabUI_AddButton(ui, ID_BTN_ONCE, "Выполнить замер (в таблицу)", LABUI_BTN_PRIMARY, on_once, &app);
    LabUI_AddButtonPair(ui,
        ID_BTN_START, "Старт поток", LABUI_BTN_SUCCESS, on_start, &app,
        ID_BTN_STOP,  "Стоп",        LABUI_BTN_DANGER,  on_stop,  &app);
    LabUI_AddButton(ui, ID_BTN_CSV,  "Экспорт таблицы в CSV", LABUI_BTN_NORMAL, on_export, &app);

    LabUI_AddMetric(ui, ID_M_CH0,   "Текущее U (CH0)", "---", LABUI_COLOR_BLUE);
    LabUI_AddMetric(ui, ID_M_CH1,   "Текущее U (CH1)", "---", LABUI_COLOR_RED);
    LabUI_AddMetric(ui, ID_M_RMS,   "СКЗ (CH0)",       "---", LABUI_COLOR_GREEN);
    LabUI_AddMetric(ui, ID_M_BLOCK, "Размер блока",    "---", LABUI_COLOR_ORANGE);

    int tab = LabUI_AddTab(ui, "Измерения и таблица");
    LabUI_AddPlot(ui, tab, ID_PLOT_MAIN, "Осциллограмма каналов", "Время, с", "Напряжение, В", 2);
    static const char *cols[5] = { "#", "Частота, Гц", "Uтек (CH0), В", "СКЗ (CH0), В", "Кадров в блоке" };
    static const int   wids[5] = { 50, 120, 140, 140, 130 };
    LabUI_AddTable(ui, tab, ID_TBL_RESULTS, cols, wids, 5, 1);

    LabUI_AutoConnectDevice(ui, false);
    int rc = LabUI_Run(ui);
    LabUI_Destroy(ui);
    E502_StandDisconnect(&app.dev);
    return rc;
}
