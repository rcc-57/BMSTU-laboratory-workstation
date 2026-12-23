/**
 * @file ex03_lab_noise_spectrum.c
 * @brief Пример 3 (Методичка п. 2): Спектр шума измерительной электродной ячейки.
 *
 * Лабораторная работа «Исследование электродов I рода», пункт 2 порядка выполнения работы:
 *  «При выключенном генераторе наблюдать спектр шума измерительной ячейки на экране
 *   осциллографа, сделать вывод о характере шума.»
 *
 * Программа:
 *  1. Считывает блок отсчётов с канала 1 (CH0) при выключенном генераторе (1000 Гц, 1024 кадра).
 *  2. Отображает размер считанного блока (E502_StandFormatBlockInfo) и статистику шума.
 *  3. Вычисляет амплитудный спектр (СКЗ, мВ) и спектральную плотность мощности (В^2/Гц) через ДПФ.
 *  4. Находит доминирующую частотную составляющую (например, сетевую наводку 50 Гц) и шумовую полку.
 *  5. Строит наглядный ASCII-график спектра в консоли и сохраняет полный спектр в CSV для Excel.
 *
 * Запуск:
 *   ex03_lab_noise_spectrum.exe [--sim | --serial <S/N>] [--csv lab2_noise_spectrum.csv]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"

#define SPECTRUM_FRAMES 1024U
#define SPECTRUM_BINS   (SPECTRUM_FRAMES / 2U + 1U)

int main(int argc, char **argv) {
    Lab_InitConsoleUtf8();

    const char *serial = NULL;
    const char *csv_path = "lab2_noise_spectrum.csv";
    bool force_sim = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sim") == 0) {
            force_sim = true;
        } else if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = argv[++i];
        } else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc) {
            csv_path = argv[++i];
        }
    }

    printf("===========================================================================\n");
    printf(" Лабораторная работа, п. 2: Спектр шума электродной измерительной ячейки\n");
    printf("===========================================================================\n");
    printf("Условие опыта: генератор XFG1 ВЫКЛЮЧЕН, канал 1 (CH0) -> электродная ячейка.\n\n");

    E502_StandDevice dev;
    bool is_sim = false;
    if (Lab_ConnectDevice(&dev, serial, force_sim, &is_sim) != X502_ERR_OK) {
        return 1;
    }

    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 1;
    req.phy_channels[0] = LAB_CH_CELL;
    req.mode            = X502_LCH_MODE_COMM; /* общая земля G по схеме рис. 1 методички */
    req.range           = X502_ADC_RANGE_05;   /* +/-0.5 В */
    req.avg             = 1;
    req.sample_rate_hz  = 1000.0;              /* Найквист = 500 Гц, шаг df ~ 0.98 Гц */
    req.bit_depth       = E502_ADC_BIT_DEPTH;  /* 16 бит */
    req.block_length    = SPECTRUM_FRAMES;

    int32_t err = E502_StandConfigureAcq(&dev, &req);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка настройки АЦП: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    if (is_sim) {
        /* Имитация реальной ячейки: 45 мВ смещение + 6 мВ сетевая наводка 50 Гц + 3 мВ белый шум */
        E502_SimReset();
        E502_SimSetPhySignal(LAB_CH_CELL, E502_SIM_WAVE_SINE, 0.006, 50.0, 0.045, 0.003);
    }

    double samples[SPECTRUM_FRAMES];
    E502_BlockInfo info;
    err = E502_StandReadBlock(&dev, samples, SPECTRUM_FRAMES, SPECTRUM_FRAMES, 3000, &info);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка чтения блока АЦП: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    char summary[1024];
    E502_StandFormatBlockInfo(&dev, &info, summary, sizeof(summary));
    printf("%s\n", summary);

    Lab_NoiseStats nst;
    Lab_ComputeNoiseStats(samples, info.frames_read, &nst);
    printf("Смещение DC = %+.3f мВ | СКЗ шума AC = %.3f мВ | Размах = %.3f мВ\n\n",
           nst.dc_offset_v * 1000.0, nst.ac_rms_v * 1000.0, nst.peak_to_peak_v * 1000.0);

    double freqs[SPECTRUM_BINS];
    double amp_v[SPECTRUM_BINS];
    double psd[SPECTRUM_BINS];
    uint32_t bins = Lab_ComputeSpectrum(samples, info.frames_read, info.sample_rate_hz,
                                        freqs, amp_v, psd, SPECTRUM_BINS);
    if (bins < 2) {
        fprintf(stderr, "Ошибка расчёта спектра.\n");
        E502_StandDisconnect(&dev);
        return 1;
    }

    /* Поиск доминирующего пика и среднего уровня шумовой полки */
    uint32_t peak_idx = 1;
    double sum_amp = 0.0;
    for (uint32_t k = 1; k < bins; k++) {
        sum_amp += amp_v[k];
        if (amp_v[k] > amp_v[peak_idx]) peak_idx = k;
    }
    double avg_floor = sum_amp / (double)(bins - 1U);
    double peak_ratio = (avg_floor > 1e-12) ? (amp_v[peak_idx] / avg_floor) : 0.0;

    Lab_PrintAsciiSpectrum(freqs, amp_v, bins, 250.0, 20);

    printf("\nАНАЛИЗ ХАРАКТЕРА ШУМА:\n");
    printf("  Шаг по частоте (df):              %.3f Гц (диапазон 0..%.1f Гц)\n",
           freqs[1], freqs[bins - 1]);
    printf("  Максимальная гармоника:           %.2f Гц (%.3f мВ СКЗ)\n",
           freqs[peak_idx], amp_v[peak_idx] * 1000.0);
    printf("  Средняя спектральная полка:       %.4f мВ СКЗ (пик/полка = %.1f раз)\n",
           avg_floor * 1000.0, peak_ratio);
    if (peak_ratio > 5.0 && fabs(freqs[peak_idx] - 50.0) < 3.0) {
        printf("  Вывод: на фоне широкополосного шума чётко выражена сетевая наводка 50 Гц.\n");
    } else if (peak_ratio > 5.0) {
        printf("  Вывод: присутствует выраженная узкополосная помеха на %.1f Гц поверх шума.\n",
               freqs[peak_idx]);
    } else {
        printf("  Вывод: спектр близок к равномерному (широкополосному) шуму без узких пиков.\n");
    }

    FILE *fp = fopen(csv_path, "w");
    if (fp != NULL) {
        fprintf(fp, "Freq_Hz;Amp_RMS_mV;PSD_V2_per_Hz\n");
        for (uint32_t k = 0; k < bins; k++) {
            fprintf(fp, "%.4f;%.6f;%.10e\n", freqs[k], amp_v[k] * 1000.0, psd[k]);
        }
        fclose(fp);
        printf("\nПолный спектр сохранён в файл: %s\n", csv_path);
    }

    E502_StandDisconnect(&dev);
    return 0;
}
