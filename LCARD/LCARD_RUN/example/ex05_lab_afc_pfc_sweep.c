/**
 * @file ex05_lab_afc_pfc_sweep.c
 * @brief Пример 5 (Методичка п. 4, Таблица 1): Снятие АЧХ и ФЧХ электродной ячейки + экспорт в CSV.
 *
 * Лабораторная работа «Исследование электродов I рода», пункт 4 порядка выполнения работы:
 *  «Измерить зависимость модуля коэффициента передачи от частоты по 4–5 точкам в диапазоне
 *   между условно нулевой частотой и условно бесконечной частотой (см. п. 3). В процессе
 *   измерений следить, чтобы на каждой частоте амплитуда напряжения генератора была одинаковой.»
 *
 * Формирует Таблицу 1 строго по колонкам методички:
 *   Частота, Гц | Амплитуда Uвых, мВ | Амплитуда Uвх, мВ | АЧХ | Задержка, мкс | Сдвиг фазы (ФЧХ), град
 * и сохраняет её в CSV-файл (lab4_afc_pfc.csv) для построения графиков в Excel.
 *
 * Запуск:
 *   ex05_lab_afc_pfc_sweep.exe [--sim | --serial <S/N>] [--interactive] [--csv lab4_afc_pfc.csv]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"

static void wait_for_enter(const char *prompt) {
    printf("%s", prompt);
    fflush(stdout);
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
        /* ожидание Enter */
    }
}

int main(int argc, char **argv) {
    Lab_InitConsoleUtf8();

    const char *serial = NULL;
    const char *csv_path = "lab4_afc_pfc.csv";
    bool force_sim = false;
    bool interactive = false;
    double gen_amp_v = 1.0;
    double r_ohm = LAB_DEFAULT_SERIES_R_OHM;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sim") == 0) {
            force_sim = true;
        } else if (strcmp(argv[i], "--interactive") == 0) {
            interactive = true;
        } else if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = argv[++i];
        } else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc) {
            csv_path = argv[++i];
        } else if (strcmp(argv[i], "--u") == 0 && i + 1 < argc) {
            gen_amp_v = strtod(argv[++i], NULL);
        }
    }

    /* Сетка частот: f0 = 2 Гц, 5 промежуточных точек и f_inf = 500 Гц */
    const double freqs[] = { 0.1, 0.5, 1.0, 5.0, 10.0, 20.0, 50.0 };
    const size_t n_freqs = sizeof(freqs) / sizeof(freqs[0]);

    printf("================================================================================\n");
    printf(" Лабораторная работа, п. 4: Измерение АЧХ и ФЧХ электродной ячейки (Таблица 1)\n");
    printf("================================================================================\n\n");

    E502_StandDevice dev;
    bool is_sim = false;
    if (Lab_ConnectDevice(&dev, serial, force_sim, &is_sim) != X502_ERR_OK) {
        return 1;
    }

    Lab_SimCellModel sim_model = {
        r_ohm,
        18000.0,  /* Re = 18 кОм */
        0.22e-6,  /* Ce = 0.22 мкФ */
        0.035,    /* Uсм = +35 мВ */
        0.0012    /* шум 1.2 мВ */
    };
    if (is_sim) {
        E502_SimReset();
    }

    Lab_FreqPoint pts[16];
    double ref_uin_v = 0.0;

    printf("\nТаблица 1 — Данные для построения АЧХ и ФЧХ (R = %.0f кОм, 16-бит АЦП E-502):\n",
           r_ohm / 1000.0);
    printf("+------------+------------------+------------------+----------+--------------+------------------+\n");
    printf("| Частота,   | Амплитуда Uвых,  | Амплитуда Uвх,   |   АЧХ    | Задержка,    | Сдвиг фазы (ФЧХ),|\n");
    printf("|     Гц     |        мВ        |        мВ        |  |K(f)|  |     мкс      |       град       |\n");
    printf("+------------+------------------+------------------+----------+--------------+------------------+\n");

    for (size_t i = 0; i < n_freqs; i++) {
        double f = freqs[i];

        if (interactive) {
            printf("  >> Установите на генераторе f = %.1f Гц (поддерживайте Uвх ~ %.1f мВ).\n",
                   f, (ref_uin_v > 0.0 ? ref_uin_v : gen_amp_v) * 1000.0);
            wait_for_enter("  >> Нажмите Enter для замера...");
        }

        /* Подбираем частоту дискретизации и длину блока под текущую частоту сигнала */
        double fs = (f <= 20.0) ? 2000.0 : ((f <= 200.0) ? 5000.0 : 10000.0);
        uint32_t block_frames = (f <= 5.0) ? 4000U : 2000U;

        E502_AcqParams req;
        memset(&req, 0, sizeof(req));
        req.channel_count   = 2;
        req.phy_channels[0] = LAB_CH_CELL;
        req.phy_channels[1] = LAB_CH_GEN;
        req.mode            = X502_LCH_MODE_COMM;
        req.range           = X502_ADC_RANGE_5;
        req.avg             = 1;
        req.sample_rate_hz  = fs;
        req.bit_depth       = E502_ADC_BIT_DEPTH;
        req.block_length    = block_frames;

        int32_t err = E502_StandConfigureAcq(&dev, &req);
        if (err != X502_ERR_OK) {
            fprintf(stderr, "Ошибка настройки АЦП на %.1f Гц: %s\n", f, E502_StandErrorStr(err));
            E502_StandDisconnect(&dev);
            return 1;
        }

        err = Lab_MeasureFreqPoint(&dev, f, gen_amp_v, r_ohm, block_frames,
                                   is_sim ? &sim_model : NULL, &pts[i], NULL);
        if (err != X502_ERR_OK) {
            fprintf(stderr, "Ошибка измерения на %.1f Гц: %s\n", f, E502_StandErrorStr(err));
            E502_StandDisconnect(&dev);
            return 1;
        }

        if (i == 0) ref_uin_v = pts[i].u_in_amp_v;
        double drift_pct = (ref_uin_v > 1e-9)
            ? (fabs(pts[i].u_in_amp_v - ref_uin_v) / ref_uin_v * 100.0)
            : 0.0;

        printf("| %10.2f | %16.3f | %16.3f | %8.5f | %12.1f | %+16.2f |%s\n",
               pts[i].freq_hz,
               pts[i].u_out_amp_v * 1000.0,
               pts[i].u_in_amp_v  * 1000.0,
               pts[i].gain_k,
               pts[i].delay_us,
               pts[i].phase_deg,
               (drift_pct > 5.0) ? " <! Uвх!" : "");
    }
    printf("+------------+------------------+------------------+----------+--------------+------------------+\n");

    /* Расчёт Re и Ce по крайним точкам таблицы (f0 и f_inf) */
    Lab_ElectrodeParams ep;
    if (Lab_CalcReCe(r_ohm, pts[0].gain_k, pts[n_freqs - 1].freq_hz, pts[n_freqs - 1].gain_k, &ep)) {
        printf("\nОценка параметров модели по крайним точкам (%.1f Гц и %.1f Гц):\n",
               pts[0].freq_hz, pts[n_freqs - 1].freq_hz);
        printf("  Re = %.3f кОм | Ce = %.4f мкФ | Частота среза fc = %.2f Гц\n",
               ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz);
    }

    FILE *fp = fopen(csv_path, "w");
    if (fp != NULL) {
        fprintf(fp, "Freq_Hz;Uout_mV;Uin_mV;AFC_K;Delay_us;Phase_deg;Current_uA\n");
        for (size_t i = 0; i < n_freqs; i++) {
            fprintf(fp, "%.2f;%.4f;%.4f;%.6f;%.2f;%.3f;%.3f\n",
                    pts[i].freq_hz,
                    pts[i].u_out_amp_v * 1000.0,
                    pts[i].u_in_amp_v  * 1000.0,
                    pts[i].gain_k,
                    pts[i].delay_us,
                    pts[i].phase_deg,
                    pts[i].current_amp_a * 1e6);
        }
        fclose(fp);
        printf("Таблица 1 сохранена в CSV (Excel): %s\n", csv_path);
    }

    E502_StandDisconnect(&dev);
    return 0;
}
