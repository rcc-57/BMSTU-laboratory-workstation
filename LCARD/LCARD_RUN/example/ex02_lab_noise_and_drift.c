/**
 * @file ex02_lab_noise_and_drift.c
 * @brief Пример 2 (Методичка п. 1): СКЗ шума (AC), напряжение смещения (DC) и дрейф смещения.
 *
 * Лабораторная работа «Исследование электродов I рода», пункт 1 порядка выполнения работы:
 *  «При выключенном генераторе измерить среднеквадратическое значение шума электродной ячейки
 *   в канале 1 (установить режим AC couple), напряжение смещения и дрейф напряжения смещения
 *   (в режиме DC couple).»
 *
 * Использует непрерывное считывание E502_StandStreamRun() для последовательного снятия блоков
 * с канала 1 (CH0) и расчёта:
 *  - напряжения смещения Uсм (DC couple) для каждого блока;
 *  - СКЗ шума Uшум_СКЗ (AC couple — после вычитания постоянной составляющей) и размаха Upp;
 *  - скорости дрейфа напряжения смещения (мВ/с и мВ/мин) методом наименьших квадратов;
 *  - сохранения таблицы замеров в CSV-файл (для отчёта в Excel).
 *
 * Запуск:
 *   ex02_lab_noise_and_drift.exe [--sim | --serial <S/N>] [--blocks 10] [--csv lab1_noise_drift.csv]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"

#define MAX_DRIFT_POINTS 512

typedef struct {
    bool     is_sim;
    uint32_t max_blocks;
    uint32_t count;
    double   elapsed_sec;
    double   times_sec[MAX_DRIFT_POINTS];
    double   dc_volts[MAX_DRIFT_POINTS];
    double   ac_rms_volts[MAX_DRIFT_POINTS];
    double   p2p_volts[MAX_DRIFT_POINTS];
    double   sim_base_offset_v;
    double   sim_drift_v_per_s;
    double   sim_noise_amp_v;
} DriftCtx;

static bool on_noise_block(const E502_StandDevice *dev,
                           const E502_BlockInfo *info,
                           const double *volts_interleaved,
                           void *user_data) {
    (void)dev;
    DriftCtx *ctx = (DriftCtx*)user_data;

    Lab_NoiseStats st;
    if (!Lab_ComputeNoiseStats(volts_interleaved, info->frames_read, &st)) {
        return false;
    }

    double t_mid = ctx->elapsed_sec + 0.5 * info->duration_sec;
    ctx->elapsed_sec += info->duration_sec;

    if (ctx->count < MAX_DRIFT_POINTS) {
        ctx->times_sec[ctx->count]    = t_mid;
        ctx->dc_volts[ctx->count]     = st.dc_offset_v;
        ctx->ac_rms_volts[ctx->count] = st.ac_rms_v;
        ctx->p2p_volts[ctx->count]    = st.peak_to_peak_v;
        ctx->count++;
    }

    printf("  %3u | %6.2f с | %+9.4f мВ | %8.4f мВ | %8.4f мВ | %u кадров (%u байт)\n",
           ctx->count,
           t_mid,
           st.dc_offset_v * 1000.0,
           st.ac_rms_v * 1000.0,
           st.peak_to_peak_v * 1000.0,
           info->frames_read,
           info->raw_bytes);

    /* В режиме имитатора моделируем медленный поляризационный дрейф электродов */
    if (ctx->is_sim) {
        double next_dc = ctx->sim_base_offset_v + ctx->sim_drift_v_per_s * ctx->elapsed_sec;
        E502_SimSetPhySignal(LAB_CH_CELL, E502_SIM_WAVE_SINE,
                             0.0025, 50.0, next_dc, ctx->sim_noise_amp_v);
    }

    return (ctx->count < ctx->max_blocks);
}

int main(int argc, char **argv) {
    Lab_InitConsoleUtf8();

    const char *serial = NULL;
    const char *csv_path = "lab1_noise_drift.csv";
    bool force_sim = false;
    uint32_t num_blocks = 10;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sim") == 0) {
            force_sim = true;
        } else if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = argv[++i];
        } else if (strcmp(argv[i], "--blocks") == 0 && i + 1 < argc) {
            long v = strtol(argv[++i], NULL, 10);
            if (v >= 2 && v <= MAX_DRIFT_POINTS) num_blocks = (uint32_t)v;
        } else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc) {
            csv_path = argv[++i];
        }
    }

    printf("===========================================================================\n");
    printf(" Лабораторная работа, п. 1: Шум (AC), напряжение смещения (DC) и его дрейф\n");
    printf("===========================================================================\n");
    printf("Условие опыта: генератор XFG1 ВЫКЛЮЧЕН, канал 1 (CH0) -> электродная ячейка.\n\n");

    E502_StandDevice dev;
    bool is_sim = false;
    if (Lab_ConnectDevice(&dev, serial, force_sim, &is_sim) != X502_ERR_OK) {
        return 1;
    }

    /* Настройка 1 канала (CH0) с максимальной чувствительностью (+/-0.5 В), 1000 Гц, блок 1000 кадров (1 с) */
    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 1;
    req.phy_channels[0] = LAB_CH_CELL;
    req.mode            = X502_LCH_MODE_COMM; /* общая земля G по схеме рис. 1 методички */
    req.range           = X502_ADC_RANGE_05;  /* +/-0.5 В: МЗР ~ 15.3 мкВ */
    req.avg             = 1;
    req.sample_rate_hz  = 1000.0;
    req.bit_depth       = E502_ADC_BIT_DEPTH; /* 16 бит */
    req.block_length    = 1000;               /* 1.0 с на блок */

    int32_t err = E502_StandConfigureAcq(&dev, &req);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка настройки АЦП: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    E502_AcqParams actual;
    E502_StandGetAcqParams(&dev, &actual);
    printf("Параметры канала CH0: %s | %s | %.1f Гц | %u бит (МЗР = %.2f мкВ) | блок = %u кадров\n\n",
           E502_StandModeStr(actual.mode),
           E502_StandRangeStr(actual.range),
           actual.sample_rate_hz,
           actual.bit_depth,
           actual.lsb_volts * 1e6,
           actual.block_length);

    DriftCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.is_sim            = is_sim;
    ctx.max_blocks        = num_blocks;
    ctx.sim_base_offset_v = 0.0420;  /* +42.0 мВ начальный потенциал смещения электродов */
    ctx.sim_drift_v_per_s = 0.00035; /* +0.35 мВ/с (+21 мВ/мин) дрейф поляризации */
    ctx.sim_noise_amp_v   = 0.0020;  /* ~1.15 мВ СКЗ белого шума + 2.5 мВ наводка 50 Гц */

    if (is_sim) {
        E502_SimReset();
        E502_SimSetPhySignal(LAB_CH_CELL, E502_SIM_WAVE_SINE,
                             0.0025, 50.0, ctx.sim_base_offset_v, ctx.sim_noise_amp_v);
    }

    printf("   # |  Время  |  Uсм (DC)    | СКЗ шума(AC)| Размах Upp  | Размер блока\n");
    printf("-----+---------+--------------+-------------+-------------+----------------------\n");

    err = E502_StandStreamRun(&dev, actual.block_length, num_blocks, 3000, on_noise_block, &ctx);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка непрерывного сбора: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    /* Итоговые расчёты по серии */
    double avg_dc = 0.0, avg_ac_rms = 0.0, max_p2p = 0.0;
    for (uint32_t i = 0; i < ctx.count; i++) {
        avg_dc += ctx.dc_volts[i];
        avg_ac_rms += ctx.ac_rms_volts[i];
        if (ctx.p2p_volts[i] > max_p2p) max_p2p = ctx.p2p_volts[i];
    }
    avg_dc /= (double)ctx.count;
    avg_ac_rms /= (double)ctx.count;

    double slope_v_s = 0.0, total_delta_v = 0.0;
    Lab_ComputeLinearDrift(ctx.times_sec, ctx.dc_volts, ctx.count, &slope_v_s, &total_delta_v);

    printf("\nИТОГИ ИЗМЕРЕНИЯ (п. 1 методички):\n");
    printf("  Среднее напряжение смещения Uсм (DC): %+.4f мВ\n", avg_dc * 1000.0);
    printf("  Среднее СКЗ шума ячейки (AC couple):  %.4f мВ\n", avg_ac_rms * 1000.0);
    printf("  Максимальный размах шума Upp:         %.4f мВ\n", max_p2p * 1000.0);
    printf("  Полное изменение смещения за %.1f с:  %+.4f мВ\n", ctx.elapsed_sec, total_delta_v * 1000.0);
    printf("  Скорость дрейфа смещения (МНК):       %+.4f мВ/с (%+.3f мВ/мин)\n",
           slope_v_s * 1000.0, slope_v_s * 60000.0);

    FILE *fp = fopen(csv_path, "w");
    if (fp != NULL) {
        fprintf(fp, "Block;Time_s;DC_Offset_mV;Noise_AC_RMS_mV;Noise_P2P_mV\n");
        for (uint32_t i = 0; i < ctx.count; i++) {
            fprintf(fp, "%u;%.3f;%.6f;%.6f;%.6f\n",
                    i + 1U, ctx.times_sec[i],
                    ctx.dc_volts[i] * 1000.0,
                    ctx.ac_rms_volts[i] * 1000.0,
                    ctx.p2p_volts[i] * 1000.0);
        }
        fclose(fp);
        printf("\nТаблица сохранена в файл: %s\n", csv_path);
    }

    E502_StandDisconnect(&dev);
    return 0;
}
