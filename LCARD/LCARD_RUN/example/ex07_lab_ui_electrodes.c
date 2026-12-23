/**
 * @file ex07_lab_ui_electrodes.c
 * @brief Полноценное GUI-приложение для лабораторной работы «Исследование электродов I рода»
 *        (МГТУ им. Н.Э. Баумана, С.П. Скворцов), собранное на конструкторе UI (lab_ui.h).
 *
 * Реализует все пункты методических указаний в одном окне:
 *  - Вкладка 1: Двухканальный осциллограф (CH0 = Uвых, CH1 = Uвх) + п. 1 (шум AC, смещение DC, дрейф);
 *  - Вкладка 2: Спектр шума измерительной ячейки (п. 2, столбчатый ДПФ);
 *  - Вкладка 3: Графики АЧХ |K(f)| и ФЧХ phi(f) (п. 3–4, расчёт Re и Ce);
 *  - Вкладка 4: Таблица 1 (АЧХ/ФЧХ) и Таблица серий (п. 5–7) с экспортом в CSV для Excel.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"
#include "lab_ui.h"

/* Идентификаторы всех элементов интерфейса */
enum {
    /* Контролы левой панели */
    ID_R_KOHM = 100,
    ID_FREQ_HZ,
    ID_GEN_AMP_V,
    ID_RANGE_COMBO,
    ID_BLOCK_LEN,
    ID_F0_HZ,
    ID_FINF_HZ,
    ID_DIAM_MM,
    ID_SERIES_COMBO,

    ID_BTN_LIVE_START,
    ID_BTN_LIVE_STOP,
    ID_BTN_NOISE,
    ID_BTN_SPECTRUM,
    ID_BTN_CALC_RECE,
    ID_BTN_SWEEP_AFC,
    ID_BTN_RUN_SERIES,
    ID_BTN_EXPORT_CSV,
    ID_BTN_CLEAR_TBL,

    /* Карточки показателей (KPI) */
    ID_M_UOUT = 200,
    ID_M_UIN,
    ID_M_RE,
    ID_M_CE,
    ID_M_BLOCK,

    /* Графики и таблицы */
    ID_PLOT_OSC = 300,
    ID_PLOT_SPEC,
    ID_PLOT_AFC,
    ID_PLOT_PFC,
    ID_TBL_AFC,
    ID_TBL_SERIES
};

typedef struct {
    E502_StandDevice dev;
    bool             is_sim;
    bool             live_running;
    int              tab_osc;
    int              tab_spec;
    int              tab_afc;
    int              tab_tables;
    double           drift_start_dc;
    bool             has_drift_start;
    double           drift_elapsed_s;
} ElectrodesApp;

static uint32_t range_from_combo(int idx) {
    switch (idx) {
        case 0: return X502_ADC_RANGE_10;
        case 1: return X502_ADC_RANGE_5;
        case 2: return X502_ADC_RANGE_2;
        case 3: return X502_ADC_RANGE_1;
        case 4: return X502_ADC_RANGE_05;
        case 5: return X502_ADC_RANGE_02;
        default: return X502_ADC_RANGE_5;
    }
}

static bool ensure_connected(LabUI *ui, ElectrodesApp *app) {
    if (!app->dev.is_connected) {
        LabUI_MsgError(ui, "Устройство не подключено",
                       "Нажмите «Подключить» на верхней панели E-502.");
        return false;
    }
    return true;
}

static Lab_SimCellModel get_default_sim_model(double r_ohm) {
    Lab_SimCellModel mdl;
    mdl.r_series_ohm = r_ohm;
    mdl.re_ohm       = 18000.0; /* 18.0 кОм */
    mdl.ce_farad     = 0.22e-6; /* 0.22 мкФ */
    mdl.dc_offset_v  = 0.042;   /* +42 мВ потенциал электродов */
    mdl.noise_amp_v  = 0.0015;  /* 1.5 мВ шум */
    return mdl;
}

/* ============================================================================
 * Обработчики событий
 * ============================================================================ */

static void on_device_changed(LabUI *ui, bool connected, bool is_sim, void *ctx) {
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    app->is_sim = is_sim;
    if (!connected && app->live_running) {
        LabUI_SetTimer(ui, 0, NULL, NULL);
        app->live_running = false;
    }
    if (connected && is_sim) {
        E502_SimReset();
    }
}

static void capture_osc_frame(LabUI *ui, ElectrodesApp *app) {
    if (!app->dev.is_connected) return;

    double r_ohm     = LabUI_GetNumber(ui, ID_R_KOHM, 33.0) * 1000.0;
    double freq_hz   = LabUI_GetNumber(ui, ID_FREQ_HZ, 50.0);
    double gen_amp   = LabUI_GetNumber(ui, ID_GEN_AMP_V, 1.0);
    uint32_t range   = range_from_combo(LabUI_GetCombo(ui, ID_RANGE_COMBO));
    uint32_t frames  = (uint32_t)LabUI_GetNumber(ui, ID_BLOCK_LEN, 512.0);
    if (frames < 64) frames = 64;
    if (frames > 4096) frames = 4096;
    if (freq_hz < 1.0) freq_hz = 1.0;

    double fs = freq_hz * 40.0;
    if (fs < 1000.0) fs = 1000.0;
    if (fs > 20000.0) fs = 20000.0;

    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 2;
    req.phy_channels[0] = LAB_CH_CELL;
    req.phy_channels[1] = LAB_CH_GEN;
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = range;
    req.avg             = 1;
    req.sample_rate_hz  = fs;
    req.bit_depth       = E502_ADC_BIT_DEPTH;
    req.block_length    = frames;

    if (E502_StandConfigureAcq(&app->dev, &req) != X502_ERR_OK) return;

    if (app->is_sim) {
        Lab_SimCellModel mdl = get_default_sim_model(r_ohm);
        Lab_SimApplyElectrodeCell(&mdl, freq_hz, gen_amp);
    }

    double *buf = (double*)malloc((size_t)frames * 2U * sizeof(double));
    double *u0  = (double*)malloc((size_t)frames * sizeof(double));
    double *u1  = (double*)malloc((size_t)frames * sizeof(double));
    if (buf && u0 && u1) {
        E502_BlockInfo info;
        if (E502_StandReadBlock(&app->dev, buf, frames * 2U, frames, 1500, &info) == X502_ERR_OK) {
            E502_StandExtractChannel(buf, info.frames_read, 2, LAB_CH_CELL, u0);
            E502_StandExtractChannel(buf, info.frames_read, 2, LAB_CH_GEN,  u1);

            LabUI_PlotSetWaveform(ui, ID_PLOT_OSC, 0, "CH0: Uвых (ячейка)", u0,
                                  info.frames_read, info.sample_rate_hz, LABUI_COLOR_BLUE);
            LabUI_PlotSetWaveform(ui, ID_PLOT_OSC, 1, "CH1: Uвх (генератор)", u1,
                                  info.frames_read, info.sample_rate_hz, LABUI_COLOR_RED);

            Lab_FreqPoint pt;
            if (Lab_AnalyzeTwoChannelSine(u0, u1, info.frames_read, info.sample_rate_hz,
                                          info.acq_rate_hz, freq_hz, r_ohm, &pt)) {
                LabUI_SetMetricf(ui, ID_M_UOUT, "%.1f мВ", pt.u_out_amp_v * 1000.0);
                LabUI_SetMetricf(ui, ID_M_UIN,  "%.1f мВ", pt.u_in_amp_v * 1000.0);
                LabUI_SetStatusf(ui, "Осциллограф: f=%.1f Гц | |K|=%.4f | Фаза=%+.1f град | Ie=%.1f мкА | Блок=%u кадр. (%u байт)",
                                 freq_hz, pt.gain_k, pt.phase_deg, pt.current_amp_a * 1e6,
                                 info.frames_read, info.raw_bytes);
            }
            LabUI_SetMetricf(ui, ID_M_BLOCK, "%u (%u Б)", info.frames_read, info.raw_bytes);
        }
    }
    free(buf);
    free(u0);
    free(u1);
}

static void on_live_tick(LabUI *ui, void *ctx) {
    capture_osc_frame(ui, (ElectrodesApp*)ctx);
}

static void on_live_start(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    if (!ensure_connected(ui, app)) return;
    LabUI_SelectTab(ui, app->tab_osc);
    app->live_running = true;
    capture_osc_frame(ui, app);
    LabUI_SetTimer(ui, 120, on_live_tick, app);
    LabUI_Logf(ui, "Запущен непрерывный осциллограф (обновление каждые 120 мс).");
}

static void on_live_stop(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    LabUI_SetTimer(ui, 0, NULL, NULL);
    app->live_running = false;
    LabUI_Logf(ui, "Непрерывный осциллограф остановлен.");
}

/* П. 1 методички: шум AC, смещение DC и дрейф при выключенном генераторе */
static void on_measure_noise(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    if (!ensure_connected(ui, app)) return;
    if (app->live_running) on_live_stop(ui, 0, app);
    LabUI_SelectTab(ui, app->tab_osc);

    const uint32_t frames = 1000U;
    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 1;
    req.phy_channels[0] = LAB_CH_CELL;
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = X502_ADC_RANGE_05; /* +/-0.5 В для высокой точности */
    req.avg             = 1;
    req.sample_rate_hz  = 1000.0;
    req.bit_depth       = E502_ADC_BIT_DEPTH;
    req.block_length    = frames;

    if (E502_StandConfigureAcq(&app->dev, &req) != X502_ERR_OK) return;

    if (app->is_sim) {
        app->drift_elapsed_s += 1.0;
        double dc = 0.042 + 0.00035 * app->drift_elapsed_s;
        E502_SimSetPhySignal(LAB_CH_CELL, E502_SIM_WAVE_SINE, 0.0025, 50.0, dc, 0.0020);
    }

    double samples[1000];
    E502_BlockInfo info;
    if (E502_StandReadBlock(&app->dev, samples, frames, frames, 2000, &info) == X502_ERR_OK) {
        Lab_NoiseStats st;
        Lab_ComputeNoiseStats(samples, info.frames_read, &st);

        LabUI_PlotClear(ui, ID_PLOT_OSC);
        LabUI_PlotSetWaveform(ui, ID_PLOT_OSC, 0, "CH0: Шум ячейки (ген. выкл.)",
                              samples, info.frames_read, info.sample_rate_hz, LABUI_COLOR_TEAL);

        LabUI_SetMetricf(ui, ID_M_UOUT, "%+.2f мВ DC", st.dc_offset_v * 1000.0);
        LabUI_SetMetricf(ui, ID_M_UIN,  "%.3f мВ AC",  st.ac_rms_v * 1000.0);
        LabUI_SetMetricf(ui, ID_M_BLOCK, "%u (%u Б)", info.frames_read, info.raw_bytes);

        if (!app->has_drift_start) {
            app->drift_start_dc  = st.dc_offset_v;
            app->has_drift_start = true;
            LabUI_Logf(ui, "[П.1] Смещение DC = %+.3f мВ | СКЗ шума AC = %.3f мВ | Размах = %.3f мВ.",
                       st.dc_offset_v * 1000.0, st.ac_rms_v * 1000.0, st.peak_to_peak_v * 1000.0);
        } else {
            double delta_mv = (st.dc_offset_v - app->drift_start_dc) * 1000.0;
            LabUI_Logf(ui, "[П.1] Смещение DC = %+.3f мВ (дрейф %+.3f мВ) | СКЗ шума AC = %.3f мВ | Размах = %.3f мВ.",
                       st.dc_offset_v * 1000.0, delta_mv, st.ac_rms_v * 1000.0, st.peak_to_peak_v * 1000.0);
        }
    }
}

/* П. 2 методички: спектр шума (ДПФ) */
static void on_measure_spectrum(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    if (!ensure_connected(ui, app)) return;
    if (app->live_running) on_live_stop(ui, 0, app);
    LabUI_SelectTab(ui, app->tab_spec);

    const uint32_t frames = 1024U;
    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 1;
    req.phy_channels[0] = LAB_CH_CELL;
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = X502_ADC_RANGE_05;
    req.avg             = 1;
    req.sample_rate_hz  = 1000.0;
    req.bit_depth       = E502_ADC_BIT_DEPTH;
    req.block_length    = frames;

    if (E502_StandConfigureAcq(&app->dev, &req) != X502_ERR_OK) return;

    if (app->is_sim) {
        E502_SimSetPhySignal(LAB_CH_CELL, E502_SIM_WAVE_SINE, 0.006, 50.0, 0.045, 0.003);
    }

    double samples[1024];
    E502_BlockInfo info;
    if (E502_StandReadBlock(&app->dev, samples, frames, frames, 2000, &info) != X502_ERR_OK) return;

    double freqs[513], amp_v[513], amp_mv[513];
    uint32_t bins = Lab_ComputeSpectrum(samples, info.frames_read, info.sample_rate_hz,
                                        freqs, amp_v, NULL, 513);
    uint32_t peak_idx = 1;
    uint32_t show_bins = 0;
    for (uint32_t k = 0; k < bins; k++) {
        amp_mv[k] = amp_v[k] * 1000.0;
        if (k >= 1 && amp_v[k] > amp_v[peak_idx]) peak_idx = k;
        if (freqs[k] <= 250.0) show_bins = k + 1U;
    }

    LabUI_PlotSetXLimits(ui, ID_PLOT_SPEC, false, 0.0, 250.0);
    LabUI_PlotSetSeries(ui, ID_PLOT_SPEC, 0, "Спектр шума (мВ СКЗ)",
                        freqs + 1, amp_mv + 1, (show_bins > 1 ? show_bins - 1U : 0),
                        LABUI_COLOR_PURPLE, LABUI_SERIES_BARS);

    LabUI_SetMetricf(ui, ID_M_BLOCK, "%u (%u Б)", info.frames_read, info.raw_bytes);
    LabUI_Logf(ui, "[П.2] Спектр шума (df=%.2f Гц): максимум на %.1f Гц = %.3f мВ СКЗ.",
               freqs[1], freqs[peak_idx], amp_mv[peak_idx]);
}

/* П. 3 методички: двухчастотный расчёт Re и Ce */
static void on_calc_re_ce(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    if (!ensure_connected(ui, app)) return;
    if (app->live_running) on_live_stop(ui, 0, app);

    double r_ohm   = LabUI_GetNumber(ui, ID_R_KOHM, 33.0) * 1000.0;
    double f0_hz   = LabUI_GetNumber(ui, ID_F0_HZ, 2.0);
    double finf_hz = LabUI_GetNumber(ui, ID_FINF_HZ, 200.0);
    double gen_amp = LabUI_GetNumber(ui, ID_GEN_AMP_V, 1.0);
    uint32_t range = range_from_combo(LabUI_GetCombo(ui, ID_RANGE_COMBO));

    if (!app->is_sim) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Установите на генераторе f0 = %.2f Гц (Uвх = %.2f В) и нажмите OK.",
                 f0_hz, gen_amp);
        LabUI_MsgInfo(ui, "Шаг 1: условно «нулевая» частота f0", msg);
    }

    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 2;
    req.phy_channels[0] = LAB_CH_CELL;
    req.phy_channels[1] = LAB_CH_GEN;
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = range;
    req.avg             = 1;
    req.sample_rate_hz  = 2000.0;
    req.bit_depth       = E502_ADC_BIT_DEPTH;
    req.block_length    = 4000;
    E502_StandConfigureAcq(&app->dev, &req);

    Lab_SimCellModel mdl = get_default_sim_model(r_ohm);
    Lab_FreqPoint p0, pinf;
    if (Lab_MeasureFreqPoint(&app->dev, f0_hz, gen_amp, r_ohm, 4000,
                             app->is_sim ? &mdl : NULL, &p0, NULL) != X502_ERR_OK) {
        LabUI_MsgError(ui, "Ошибка измерения", "Не удалось считать блок на f0.");
        return;
    }

    if (!app->is_sim) {
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "Установите на генераторе f_inf = %.2f Гц.\nПоддерживайте Uвх ~ %.1f мВ и нажмите OK.",
                 finf_hz, p0.u_in_amp_v * 1000.0);
        LabUI_MsgInfo(ui, "Шаг 2: условно «бесконечная» частота f_inf", msg);
    }

    req.sample_rate_hz = (finf_hz * 20.0 > 4000.0) ? (finf_hz * 20.0) : 4000.0;
    if (req.sample_rate_hz > 50000.0) req.sample_rate_hz = 50000.0;
    req.block_length = 2000;
    E502_StandConfigureAcq(&app->dev, &req);

    if (Lab_MeasureFreqPoint(&app->dev, finf_hz, gen_amp, r_ohm, 2000,
                             app->is_sim ? &mdl : NULL, &pinf, NULL) != X502_ERR_OK) {
        LabUI_MsgError(ui, "Ошибка измерения", "Не удалось считать блок на f_inf.");
        return;
    }

    Lab_ElectrodeParams ep;
    if (Lab_CalcReCe(r_ohm, p0.gain_k, finf_hz, pinf.gain_k, &ep)) {
        LabUI_SetMetricf(ui, ID_M_UOUT, "%.1f мВ", p0.u_out_amp_v * 1000.0);
        LabUI_SetMetricf(ui, ID_M_UIN,  "%.1f мВ", p0.u_in_amp_v * 1000.0);
        LabUI_SetMetricf(ui, ID_M_RE,   "%.2f кОм", ep.re_ohm / 1000.0);
        LabUI_SetMetricf(ui, ID_M_CE,   "%.3f мкФ", ep.ce_farad * 1e6);
        LabUI_Logf(ui, "[П.3] K0=%.4f (%.1f Гц), K_inf=%.4f (%.1f Гц) => Re = %.3f кОм, Ce = %.4f мкФ, fc = %.1f Гц.",
                   p0.gain_k, f0_hz, pinf.gain_k, finf_hz,
                   ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz);
    } else {
        LabUI_MsgError(ui, "Расчёт Re/Ce", "Некорректное соотношение K0 и K_inf (проверьте частоты и сигнал).");
    }
}

/* П. 4 методички: снятие АЧХ и ФЧХ (Таблица 1) */
static void on_sweep_afc(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    if (!ensure_connected(ui, app)) return;
    if (app->live_running) on_live_stop(ui, 0, app);
    LabUI_SelectTab(ui, app->tab_afc);

    const double freqs[] = { 2.0, 10.0, 25.0, 50.0, 100.0, 200.0, 500.0 };
    const uint32_t nf = (uint32_t)(sizeof(freqs) / sizeof(freqs[0]));
    double r_ohm   = LabUI_GetNumber(ui, ID_R_KOHM, 33.0) * 1000.0;
    double gen_amp = LabUI_GetNumber(ui, ID_GEN_AMP_V, 1.0);
    uint32_t range = range_from_combo(LabUI_GetCombo(ui, ID_RANGE_COMBO));
    Lab_SimCellModel mdl = get_default_sim_model(r_ohm);

    double xs[16], gains[16], phases[16];
    LabUI_TableClear(ui, ID_TBL_AFC);

    for (uint32_t i = 0; i < nf; i++) {
        double f = freqs[i];
        if (!app->is_sim) {
            char msg[200];
            snprintf(msg, sizeof(msg), "Точка %u/%u: установите на генераторе f = %.1f Гц (Uвх = %.2f В) и нажмите OK.",
                     i + 1U, nf, f, gen_amp);
            LabUI_MsgInfo(ui, "Снятие Таблицы 1 (АЧХ / ФЧХ)", msg);
        }

        double fs = (f <= 20.0) ? 2000.0 : ((f <= 200.0) ? 5000.0 : 10000.0);
        uint32_t blk = (f <= 5.0) ? 4000U : 2000U;
        E502_AcqParams req;
        memset(&req, 0, sizeof(req));
        req.channel_count   = 2;
        req.phy_channels[0] = LAB_CH_CELL;
        req.phy_channels[1] = LAB_CH_GEN;
        req.mode            = X502_LCH_MODE_COMM;
        req.range           = range;
        req.avg             = 1;
        req.sample_rate_hz  = fs;
        req.bit_depth       = E502_ADC_BIT_DEPTH;
        req.block_length    = blk;
        E502_StandConfigureAcq(&app->dev, &req);

        Lab_FreqPoint pt;
        if (Lab_MeasureFreqPoint(&app->dev, f, gen_amp, r_ohm, blk,
                                 app->is_sim ? &mdl : NULL, &pt, NULL) != X502_ERR_OK) {
            continue;
        }
        xs[i]     = pt.freq_hz;
        gains[i]  = pt.gain_k;
        phases[i] = pt.phase_deg;

        char c0[32], c1[32], c2[32], c3[32], c4[32], c5[32];
        snprintf(c0, sizeof(c0), "%.2f", pt.freq_hz);
        snprintf(c1, sizeof(c1), "%.2f", pt.u_out_amp_v * 1000.0);
        snprintf(c2, sizeof(c2), "%.2f", pt.u_in_amp_v * 1000.0);
        snprintf(c3, sizeof(c3), "%.5f", pt.gain_k);
        snprintf(c4, sizeof(c4), "%.1f", pt.delay_us);
        snprintf(c5, sizeof(c5), "%+.2f", pt.phase_deg);
        const char *row[6] = { c0, c1, c2, c3, c4, c5 };
        LabUI_TableAddRow(ui, ID_TBL_AFC, row, 6);
    }

    LabUI_PlotSetSeries(ui, ID_PLOT_AFC, 0, "АЧХ |K(f)|", xs, gains, nf,
                        LABUI_COLOR_BLUE, LABUI_SERIES_LINE_POINTS);
    LabUI_PlotSetSeries(ui, ID_PLOT_PFC, 0, "ФЧХ phi(f), град", xs, phases, nf,
                        LABUI_COLOR_RED, LABUI_SERIES_LINE_POINTS);

    Lab_ElectrodeParams ep;
    if (Lab_CalcReCe(r_ohm, gains[0], xs[nf - 1], gains[nf - 1], &ep)) {
        LabUI_SetMetricf(ui, ID_M_RE, "%.2f кОм", ep.re_ohm / 1000.0);
        LabUI_SetMetricf(ui, ID_M_CE, "%.3f мкФ", ep.ce_farad * 1e6);
        LabUI_Logf(ui, "[П.4] Снята Таблица 1 (%u точек): Re = %.3f кОм, Ce = %.4f мкФ, fc = %.1f Гц.",
                   nf, ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz);
    }
}

/* П. 5–7 методички: серии измерений Re, Ce */
static void on_run_series(LabUI *ui, int id, void *ctx) {
    (void)id;
    ElectrodesApp *app = (ElectrodesApp*)ctx;
    if (!ensure_connected(ui, app)) return;
    if (app->live_running) on_live_stop(ui, 0, app);
    LabUI_SelectTab(ui, app->tab_tables);

    int mode = LabUI_GetCombo(ui, ID_SERIES_COMBO); /* 0=U/Ie, 1=Area, 2=NaCl */
    double r_ohm   = LabUI_GetNumber(ui, ID_R_KOHM, 33.0) * 1000.0;
    double f0_hz   = LabUI_GetNumber(ui, ID_F0_HZ, 2.0);
    double finf_hz = LabUI_GetNumber(ui, ID_FINF_HZ, 200.0);
    double diam_mm = LabUI_GetNumber(ui, ID_DIAM_MM, 6.0);
    uint32_t range = range_from_combo(LabUI_GetCombo(ui, ID_RANGE_COMBO));

    const double vals_amp[5]  = { 0.2, 0.5, 1.0, 2.0, 3.0 };
    const double vals_dep[5]  = { 10.0, 20.0, 30.0, 40.0, 50.0 };
    const double vals_salt[5] = { 1.0, 5.0, 9.0, 20.0, 40.0 };

    const double ref_area = Lab_CalcCylinderAreaCm2(diam_mm, 25.0, true);
    int added = 0;

    for (int i = 0; i < 5; i++) {
        double u_gen = 1.0, h = 25.0, c_salt = 9.0;
        const char *sname = "П.5 U/Ie";
        char cond[64];

        Lab_SimCellModel mdl = get_default_sim_model(r_ohm);
        if (mode == 0) {
            u_gen = vals_amp[i];
            mdl.re_ohm   = 22000.0 / (1.0 + 0.18 * u_gen);
            mdl.ce_farad = 0.20e-6 * (1.0 + 0.10 * u_gen);
            snprintf(cond, sizeof(cond), "Uвх=%.2f В", u_gen);
        } else if (mode == 1) {
            sname = "П.6 Площадь";
            h = vals_dep[i];
            double area = Lab_CalcCylinderAreaCm2(diam_mm, h, true);
            double sc = area / ref_area;
            mdl.re_ohm   = 18000.0 / sc;
            mdl.ce_farad = 0.22e-6 * sc;
            snprintf(cond, sizeof(cond), "h=%.0f мм (S=%.2f см^2)", h, area);
        } else {
            sname = "П.7 Соль NaCl";
            c_salt = vals_salt[i];
            mdl.re_ohm   = 18000.0 / pow(c_salt / 9.0, 0.35);
            mdl.ce_farad = 0.22e-6 * pow(c_salt / 9.0, 0.25);
            snprintf(cond, sizeof(cond), "NaCl=%.1f г/л", c_salt);
        }

        E502_AcqParams req;
        memset(&req, 0, sizeof(req));
        req.channel_count   = 2;
        req.phy_channels[0] = LAB_CH_CELL;
        req.phy_channels[1] = LAB_CH_GEN;
        req.mode            = X502_LCH_MODE_COMM;
        req.range           = range;
        req.avg             = 1;
        req.sample_rate_hz  = 2000.0;
        req.bit_depth       = E502_ADC_BIT_DEPTH;
        req.block_length    = 2000;
        E502_StandConfigureAcq(&app->dev, &req);

        Lab_FreqPoint lo, hi;
        if (Lab_MeasureFreqPoint(&app->dev, f0_hz, u_gen, r_ohm, 2000,
                                 app->is_sim ? &mdl : NULL, &lo, NULL) != X502_ERR_OK) continue;

        req.sample_rate_hz = 5000.0;
        E502_StandConfigureAcq(&app->dev, &req);
        if (Lab_MeasureFreqPoint(&app->dev, finf_hz, u_gen, r_ohm, 2000,
                                 app->is_sim ? &mdl : NULL, &hi, NULL) != X502_ERR_OK) continue;

        Lab_ElectrodeParams ep;
        if (!Lab_CalcReCe(r_ohm, lo.gain_k, finf_hz, hi.gain_k, &ep)) continue;

        char c_u[32], c_i[32], c_re[32], c_ce[32], c_fc[32];
        snprintf(c_u,  sizeof(c_u),  "%.2f", lo.u_out_amp_v * 1000.0);
        snprintf(c_i,  sizeof(c_i),  "%.2f", lo.current_amp_a * 1e6);
        snprintf(c_re, sizeof(c_re), "%.3f", ep.re_ohm / 1000.0);
        snprintf(c_ce, sizeof(c_ce), "%.4f", ep.ce_farad * 1e6);
        snprintf(c_fc, sizeof(c_fc), "%.1f", ep.fc_hz);
        const char *row[7] = { sname, cond, c_u, c_i, c_re, c_ce, c_fc };
        LabUI_TableAddRow(ui, ID_TBL_SERIES, row, 7);
        added++;
    }
    LabUI_Logf(ui, "[П.5–7] Выполнена серия (%d точек), добавлено в таблицу серий.", added);
}

static void on_export_csv(LabUI *ui, int id, void *ctx) {
    (void)id;
    (void)ctx;
    int target_tbl = (LabUI_TableRowCount(ui, ID_TBL_SERIES) > 0) ? ID_TBL_SERIES : ID_TBL_AFC;
    const char *def_name = (target_tbl == ID_TBL_SERIES) ? "lab567_series.csv" : "lab4_table1_afc_pfc.csv";

    char path[512];
    if (LabUI_SaveCsvDialog(ui, def_name, path, sizeof(path))) {
        if (LabUI_TableExportCsv(ui, target_tbl, path)) {
            LabUI_Logf(ui, "Таблица экспортирована в CSV (Excel): %s", path);
        } else {
            LabUI_MsgError(ui, "Ошибка записи", "Не удалось сохранить CSV-файл.");
        }
    }
}

static void on_clear_tables(LabUI *ui, int id, void *ctx) {
    (void)id; (void)ctx;
    LabUI_TableClear(ui, ID_TBL_AFC);
    LabUI_TableClear(ui, ID_TBL_SERIES);
    LabUI_Logf(ui, "Таблицы очищены.");
}

/* ============================================================================
 * Точка входа: сборка интерфейса на конструкторе LabUI
 * ============================================================================ */

int main(void) {
    ElectrodesApp app;
    memset(&app, 0, sizeof(app));
    E502_StandInitStruct(&app.dev);

    LabUI *ui = LabUI_Create("Исследование электродов I рода — L-Card E-502 (Конструктор LabUI)", 1320, 840);
    if (ui == NULL) return 1;

    /* 1. Верхняя панель подключения E-502 */
    LabUI_EnableDeviceBar(ui, &app.dev, on_device_changed, &app);

    /* 2. Левая панель управления */
    LabUI_AddSection(ui, "Схема и параметры АЦП");
    LabUI_AddNumber(ui, ID_R_KOHM,    "Резистор R, кОм:", 33.0, 1);
    LabUI_AddNumber(ui, ID_FREQ_HZ,   "Частота f, Гц:",   50.0, 1);
    LabUI_AddNumber(ui, ID_GEN_AMP_V, "Амплитуда Uвх, В:", 1.0, 2);
    LabUI_AddNumber(ui, ID_BLOCK_LEN, "Длина блока:",    512.0, 0);
    static const char *ranges[] = { "+/-10 В", "+/-5 В", "+/-2 В", "+/-1 В", "+/-0.5 В", "+/-0.2 В" };
    LabUI_AddCombo(ui, ID_RANGE_COMBO, "Диапазон АЦП (16 бит):", ranges, 6, 1, NULL, NULL);

    LabUI_AddSection(ui, "П. 1–2: Осциллограф и шум");
    LabUI_AddButtonPair(ui,
        ID_BTN_LIVE_START, "Старт осцилл.", LABUI_BTN_SUCCESS, on_live_start, &app,
        ID_BTN_LIVE_STOP,  "Стоп",          LABUI_BTN_DANGER,  on_live_stop,  &app);
    LabUI_AddButton(ui, ID_BTN_NOISE,    "П.1: Шум (AC) и смещение (DC)", LABUI_BTN_NORMAL, on_measure_noise, &app);
    LabUI_AddButton(ui, ID_BTN_SPECTRUM, "П.2: Спектр шума (ДПФ)",        LABUI_BTN_NORMAL, on_measure_spectrum, &app);

    LabUI_AddSection(ui, "П. 3–4: Re, Ce и АЧХ / ФЧХ");
    LabUI_AddNumber(ui, ID_F0_HZ,   "f0 («нулевая»), Гц:",     2.0, 1);
    LabUI_AddNumber(ui, ID_FINF_HZ, "f_inf («беск.»), Гц:",  200.0, 1);
    LabUI_AddButton(ui, ID_BTN_CALC_RECE, "П.3: Рассчитать Re и Ce",     LABUI_BTN_PRIMARY, on_calc_re_ce, &app);
    LabUI_AddButton(ui, ID_BTN_SWEEP_AFC, "П.4: Снять АЧХ и ФЧХ (Табл.1)", LABUI_BTN_PRIMARY, on_sweep_afc, &app);

    LabUI_AddSection(ui, "П. 5–7: Серии и Excel");
    LabUI_AddNumber(ui, ID_DIAM_MM, "Диаметр d (М6/М8), мм:", 6.0, 1);
    static const char *series_modes[] = {
        "П.5: От амплитуды U и тока Ie",
        "П.6: От площади (глубины h)",
        "П.7: От концентрации NaCl"
    };
    LabUI_AddCombo(ui, ID_SERIES_COMBO, "Серия измерений:", series_modes, 3, 1, NULL, NULL);
    LabUI_AddButton(ui, ID_BTN_RUN_SERIES, "Выполнить серию (п. 5–7)", LABUI_BTN_SUCCESS, on_run_series, &app);
    LabUI_AddButtonPair(ui,
        ID_BTN_EXPORT_CSV, "Экспорт CSV", LABUI_BTN_NORMAL, on_export_csv,   &app,
        ID_BTN_CLEAR_TBL,  "Очистить",    LABUI_BTN_DANGER, on_clear_tables, &app);

    /* 3. Карточки показателей (KPI) */
    LabUI_AddMetric(ui, ID_M_UOUT,  "Ячейка Uвых (CH0)",  "---", LABUI_COLOR_BLUE);
    LabUI_AddMetric(ui, ID_M_UIN,   "Генератор Uвх (CH1)","---", LABUI_COLOR_RED);
    LabUI_AddMetric(ui, ID_M_RE,    "Сопротивление Re",   "---", LABUI_COLOR_GREEN);
    LabUI_AddMetric(ui, ID_M_CE,    "Ёмкость Ce",         "---", LABUI_COLOR_PURPLE);
    LabUI_AddMetric(ui, ID_M_BLOCK, "Блок АЦП (кадры)",   "---", LABUI_COLOR_ORANGE);

    /* 4. Вкладки, графики и таблицы */
    app.tab_osc    = LabUI_AddTab(ui, "Осциллограф / Шум (п. 1)");
    app.tab_spec   = LabUI_AddTab(ui, "Спектр шума (п. 2)");
    app.tab_afc    = LabUI_AddTab(ui, "АЧХ и ФЧХ (п. 3–4)");
    app.tab_tables = LabUI_AddTab(ui, "Таблицы и Серии (п. 4–8)");

    LabUI_AddPlot(ui, app.tab_osc,  ID_PLOT_OSC,
                  "Двухканальная осциллограмма (CH0 = Uвых ячейки, CH1 = Uвх генератора)",
                  "Время, с", "Напряжение, В", 1);

    LabUI_AddPlot(ui, app.tab_spec, ID_PLOT_SPEC,
                  "Амплитудный спектр шума электродной ячейки (ДПФ с окном Ханна)",
                  "Частота, Гц", "Амплитуда шума (СКЗ), мВ", 1);

    LabUI_AddPlot(ui, app.tab_afc,  ID_PLOT_AFC,
                  "Амплитудно-частотная характеристика (АЧХ) электродной ячейки",
                  "Частота, Гц", "АЧХ |K(f)| = Uвых / Uвх", 1);
    LabUI_AddPlot(ui, app.tab_afc,  ID_PLOT_PFC,
                  "Фазо-частотная характеристика (ФЧХ) электродной ячейки",
                  "Частота, Гц", "Сдвиг фазы, град", 1);

    static const char *cols_afc[6] = {
        "Частота, Гц", "Uвых, мВ", "Uвх, мВ", "АЧХ |K(f)|", "Задержка, мкс", "ФЧХ, град"
    };
    static const int widths_afc[6] = { 100, 105, 105, 105, 115, 105 };
    LabUI_AddTable(ui, app.tab_tables, ID_TBL_AFC, cols_afc, widths_afc, 6, 1);

    static const char *cols_ser[7] = {
        "Серия", "Условие опыта", "Uвых(f0), мВ", "Ток Ie, мкА", "Re, кОм", "Ce, мкФ", "fc, Гц"
    };
    static const int widths_ser[7] = { 110, 175, 100, 95, 90, 90, 80 };
    LabUI_AddTable(ui, app.tab_tables, ID_TBL_SERIES, cols_ser, widths_ser, 7, 1);

    /* Автоматически подключаем первый доступный E-502 (или имитатор) и делаем первый замер */
    if (LabUI_AutoConnectDevice(ui, false)) {
        capture_osc_frame(ui, &app);
    }

    int rc = LabUI_Run(ui);
    LabUI_Destroy(ui);
    E502_StandDisconnect(&app.dev);
    return rc;
}
